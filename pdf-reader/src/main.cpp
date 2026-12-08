// 纸间：用 GTK 和 Poppler 在本地阅读 PDF。文件不会上传。

#include <poppler.h>

#include <gtk/gtk.h>

#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

constexpr const char *kHint =
    "↑ ↓ 或 PageUp / PageDown 翻页。滚到页顶或页底后，继续滚动会翻页。";

constexpr double kZooms[] = {0.5, 0.75, 1.0, 1.5, 2.0};

const char *zoom_label(double zoom) {
  if (zoom == 0.5) return "50%";
  if (zoom == 0.75) return "75%";
  if (zoom == 1.0) return "100%";
  if (zoom == 1.5) return "150%";
  if (zoom == 2.0) return "200%";
  return "?";
}

const char *zoom_tooltip(double zoom) {
  if (zoom == 0.5) return "缩小到 50%";
  if (zoom == 0.75) return "缩小到 75%";
  if (zoom == 1.0) return "原始大小";
  if (zoom == 1.5) return "放大到 150%";
  if (zoom == 2.0) return "放大到 200%";
  return "";
}

struct ZoomButton {
  GtkWidget *widget = nullptr;
  double zoom = 1.0;
};

class App {
 public:
  int run(int argc, char **argv);

 private:
  static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data);
  static gboolean on_scroll(GtkWidget *widget, GdkEventScroll *event, gpointer data);
  static gboolean on_key(GtkWidget *widget, GdkEventKey *event, gpointer data);
  static void on_zoom_clicked(GtkButton *button, gpointer data);
  static void on_destroy(GtkWidget *widget, gpointer data);
  static gboolean on_command(GIOChannel *channel, GIOCondition condition, gpointer data);
  static gboolean on_layout(gpointer data);

  void build_ui();
  void open_dialog();
  void open_sample();
  void close_document();
  bool open_path(const std::string &path);
  void set_page(int page);
  void set_zoom(double zoom);
  void mark_zoom();
  void render_page();
  void update_controls();
  void set_status(const std::string &text, bool error);
  void show_error(const std::string &text);
  void capture_scroll();
  void apply_scroll();
  void schedule_layout();
  void trace();
  void save_shot(const std::string &path);
  void command(const std::string &line);
  void watch_commands();
  std::string find_sample() const;
  bool focused_on_entry() const;

  GtkWidget *window_ = nullptr;
  GtkWidget *toolbar_ = nullptr;
  GtkWidget *filename_ = nullptr;
  GtkWidget *prev_ = nullptr;
  GtkWidget *next_ = nullptr;
  GtkWidget *entry_ = nullptr;
  GtkWidget *total_ = nullptr;
  GtkWidget *stack_ = nullptr;
  GtkWidget *scrolled_ = nullptr;
  GtkWidget *pad_ = nullptr;
  GtkWidget *drawing_ = nullptr;
  GtkWidget *status_ = nullptr;
  GtkWidget *open_ = nullptr;
  GtkWidget *sample_ = nullptr;
  GtkWidget *close_item_ = nullptr;
  std::vector<ZoomButton> zooms_;

  PopplerDocument *doc_ = nullptr;
  cairo_surface_t *surface_ = nullptr;
  std::string path_;
  int page_ = 0;
  int pages_ = 0;
  double zoom_ = 1.0;
  bool scroll_top_ = false;
  bool have_ratio_ = false;
  double v_ratio_ = 0;
  double h_ratio_ = 0;
  guint layout_idle_ = 0;
  double wheel_accum_ = 0;
  guint32 flip_lock_until_ = 0;
  int flip_lock_direction_ = 0;
  bool cmd_ = false;
  std::string pending_shot_;
};

std::string executable_dir() {
#ifdef _WIN32
  wchar_t buffer[32768];
  const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
  if (length == 0 || length >= sizeof(buffer) / sizeof(buffer[0])) return ".";
  return std::filesystem::path(buffer).parent_path().u8string();
#else
  char buffer[4096];
  const ssize_t length = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (length < 0) return ".";
  buffer[length] = '\0';
  return std::filesystem::path(buffer).parent_path().string();
#endif
}

std::string today_label() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "日期： %d年%d月%d日", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
  return buffer;
}

std::string basename_of(const std::string &path) {
  const auto slash = path.find_last_of("/\\");
  if (slash == std::string::npos) return path;
  return path.substr(slash + 1);
}

bool ends_with_pdf(const std::string &path) {
  if (path.size() < 4) return false;
  std::string ext = path.substr(path.size() - 4);
  for (char &character : ext) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return ext == ".pdf";
}

std::string message_for(const GError *error) {
  if (error && error->domain == poppler_error_quark() && error->code == POPPLER_ERROR_ENCRYPTED) {
    return "这个 PDF 有打开密码，目前打不开加密文件。";
  }
  return "无法读取这个文件。请确认它是有效的 PDF。";
}

gboolean App::on_draw(GtkWidget *, cairo_t *cr, gpointer data) {
  auto *app = static_cast<App *>(data);
  if (!app->surface_) {
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    return FALSE;
  }
  cairo_set_source_surface(cr, app->surface_, 0, 0);
  cairo_paint(cr);
  return FALSE;
}

gboolean App::on_scroll(GtkWidget *, GdkEventScroll *event, gpointer data) {
  auto *app = static_cast<App *>(data);
  if (!app->doc_) return FALSE;
  if (event->state & (GDK_CONTROL_MASK | GDK_META_MASK)) return FALSE;

  double delta = 0;
  if (event->direction == GDK_SCROLL_UP) {
    delta = -1;
  } else if (event->direction == GDK_SCROLL_DOWN) {
    delta = 1;
  } else if (event->direction == GDK_SCROLL_SMOOTH) {
    double dx = 0;
    gdk_event_get_scroll_deltas(reinterpret_cast<GdkEvent *>(event), &dx, &delta);
  }
  if (delta == 0) return FALSE;

  auto *vertical = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(app->scrolled_));
  const double value = gtk_adjustment_get_value(vertical);
  const double upper = gtk_adjustment_get_upper(vertical);
  const double page = gtk_adjustment_get_page_size(vertical);
  const bool at_top = value <= 1;
  const bool at_bottom = value + page >= upper - 1;
  const bool going_down = delta > 0;
  if ((going_down && !at_bottom) || (!going_down && !at_top)) {
    app->wheel_accum_ = 0;
    return FALSE;
  }

  const guint32 now = event->time;
  const int direction = delta > 0 ? 1 : -1;
  if (now < app->flip_lock_until_ && direction == app->flip_lock_direction_) return TRUE;
  if (app->wheel_accum_ != 0 && (app->wheel_accum_ > 0) != going_down) app->wheel_accum_ = 0;
  app->wheel_accum_ += delta;
  if (std::fabs(app->wheel_accum_) < 1.0) return TRUE;
  app->wheel_accum_ = 0;
  app->flip_lock_until_ = now + 420;
  app->flip_lock_direction_ = direction;
  app->set_page(app->page_ + direction);
  return TRUE;
}

gboolean App::on_key(GtkWidget *, GdkEventKey *event, gpointer data) {
  auto *app = static_cast<App *>(data);
  if (!app->doc_ || app->focused_on_entry()) return FALSE;
  if (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) {
    if ((event->state & GDK_CONTROL_MASK) && (event->keyval == GDK_KEY_o || event->keyval == GDK_KEY_O)) {
      app->open_dialog();
      return TRUE;
    }
    return FALSE;
  }
  switch (event->keyval) {
    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
    case GDK_KEY_Page_Down:
    case GDK_KEY_KP_Page_Down:
      app->set_page(app->page_ + 1);
      return TRUE;
    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
    case GDK_KEY_Page_Up:
    case GDK_KEY_KP_Page_Up:
      app->set_page(app->page_ - 1);
      return TRUE;
    case GDK_KEY_Home:
    case GDK_KEY_KP_Home:
      app->set_page(0);
      return TRUE;
    case GDK_KEY_End:
    case GDK_KEY_KP_End:
      app->set_page(app->pages_ - 1);
      return TRUE;
    default:
      return FALSE;
  }
}

void App::on_zoom_clicked(GtkButton *button, gpointer data) {
  auto *app = static_cast<App *>(data);
  for (const ZoomButton &item : app->zooms_) {
    if (item.widget == GTK_WIDGET(button)) {
      app->set_zoom(item.zoom);
      return;
    }
  }
}

void App::on_destroy(GtkWidget *, gpointer data) {
  auto *app = static_cast<App *>(data);
  if (app->layout_idle_ != 0) g_source_remove(app->layout_idle_);
  if (app->surface_) cairo_surface_destroy(app->surface_);
  if (app->doc_) g_object_unref(app->doc_);
  app->surface_ = nullptr;
  app->doc_ = nullptr;
  gtk_main_quit();
}

gboolean App::on_command(GIOChannel *channel, GIOCondition, gpointer data) {
  auto *app = static_cast<App *>(data);
  gchar *line = nullptr;
  gsize length = 0;
  const GIOStatus status = g_io_channel_read_line(channel, &line, &length, nullptr, nullptr);
  if (status == G_IO_STATUS_AGAIN) return TRUE;
  if (status != G_IO_STATUS_NORMAL || !line) return TRUE;
  std::string text(line);
  g_free(line);
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
  app->command(text);
  return TRUE;
}

gboolean App::on_layout(gpointer data) {
  auto *app = static_cast<App *>(data);
  app->layout_idle_ = 0;
  app->apply_scroll();
  if (!app->pending_shot_.empty()) {
    app->save_shot(app->pending_shot_);
    app->pending_shot_.clear();
  }
  app->trace();
  return G_SOURCE_REMOVE;
}

void App::build_ui() {
  window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(window_), "纸间");
  gtk_window_set_default_size(GTK_WINDOW(window_), 1280, 800);
  g_signal_connect(window_, "destroy", G_CALLBACK(on_destroy), this);
  g_signal_connect(window_, "key-press-event", G_CALLBACK(on_key), this);

  GtkCssProvider *provider = gtk_css_provider_new();
  const char *css = R"CSS(
    window, .desk, .toolbar { background: #f7f3eb; }
    menubar { background: #fbf8f3; border-bottom: 1px solid #e4d9cc; }
    .toolbar { background: #fbf8f3; padding: 8px 12px; }
    .desk, viewport { background: #d5cbbd; }
    label.title { font-weight: bold; }
    label.filename, label.status { color: #5c5146; }
    label.status.error { color: #8d3a2b; }
    button.open { background: #8d3a2b; color: #fff8f4; }
    button.open:hover { background: #722f23; }
    button.zoom.on {
      background-image: none;
      background-color: #8d3a2b;
      color: #fff8f4;
      border-color: #6e2c21;
    }
  )CSS";
  gtk_css_provider_load_from_data(provider, css, -1, nullptr);
  gtk_style_context_add_provider_for_screen(
      gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);

  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_container_add(GTK_CONTAINER(window_), root);

  GtkAccelGroup *accels = gtk_accel_group_new();
  gtk_window_add_accel_group(GTK_WINDOW(window_), accels);
  GtkWidget *menubar = gtk_menu_bar_new();
  gtk_box_pack_start(GTK_BOX(root), menubar, FALSE, FALSE, 0);

  GtkWidget *file_item = gtk_menu_item_new_with_label("文件");
  GtkWidget *file_menu = gtk_menu_new();
  gtk_menu_item_set_submenu(GTK_MENU_ITEM(file_item), file_menu);
  GtkWidget *open_item = gtk_menu_item_new_with_label("打开");
  gtk_widget_add_accelerator(open_item, "activate", accels, GDK_KEY_o, GDK_CONTROL_MASK, GTK_ACCEL_VISIBLE);
  g_signal_connect(open_item, "activate", G_CALLBACK(+[](GtkMenuItem *, gpointer data) {
                     static_cast<App *>(data)->open_dialog();
                   }),
                   this);
  gtk_menu_shell_append(GTK_MENU_SHELL(file_menu), open_item);
  close_item_ = gtk_menu_item_new_with_label("关闭");
  gtk_widget_add_accelerator(close_item_, "activate", accels, GDK_KEY_w, GDK_CONTROL_MASK, GTK_ACCEL_VISIBLE);
  g_signal_connect(close_item_, "activate", G_CALLBACK(+[](GtkMenuItem *, gpointer data) {
                     static_cast<App *>(data)->close_document();
                   }),
                   this);
  gtk_menu_shell_append(GTK_MENU_SHELL(file_menu), close_item_);
  gtk_menu_shell_append(GTK_MENU_SHELL(menubar), file_item);

  GtkWidget *about_item = gtk_menu_item_new_with_label("关于");
  GtkWidget *about_menu = gtk_menu_new();
  gtk_menu_item_set_submenu(GTK_MENU_ITEM(about_item), about_menu);
  const std::string date_text = today_label();
  GtkWidget *author_item = gtk_menu_item_new_with_label("作者： Charles Wei with AI");
  GtkWidget *date_item = gtk_menu_item_new_with_label(date_text.c_str());
  gtk_menu_shell_append(GTK_MENU_SHELL(about_menu), author_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(about_menu), date_item);
  gtk_menu_shell_append(GTK_MENU_SHELL(menubar), about_item);
  g_object_unref(accels);

  toolbar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_style_context_add_class(gtk_widget_get_style_context(toolbar_), "toolbar");
  gtk_box_pack_start(GTK_BOX(root), toolbar_, FALSE, FALSE, 0);

  GtkWidget *title = gtk_label_new("纸间");
  gtk_style_context_add_class(gtk_widget_get_style_context(title), "title");
  gtk_box_pack_start(GTK_BOX(toolbar_), title, FALSE, FALSE, 0);

  filename_ = gtk_label_new("尚未打开文件");
  gtk_widget_set_margin_start(filename_, 12);
  gtk_label_set_ellipsize(GTK_LABEL(filename_), PANGO_ELLIPSIZE_MIDDLE);
  gtk_label_set_max_width_chars(GTK_LABEL(filename_), 28);
  gtk_label_set_xalign(GTK_LABEL(filename_), 0);
  gtk_widget_set_hexpand(filename_, TRUE);
  gtk_style_context_add_class(gtk_widget_get_style_context(filename_), "filename");
  gtk_box_pack_start(GTK_BOX(toolbar_), filename_, TRUE, TRUE, 0);

  prev_ = gtk_button_new_with_label("上一页");
  gtk_widget_set_can_focus(prev_, FALSE);
  g_signal_connect(prev_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
                     static_cast<App *>(data)->set_page(static_cast<App *>(data)->page_ - 1);
                   }),
                   this);
  gtk_box_pack_start(GTK_BOX(toolbar_), prev_, FALSE, FALSE, 0);

  entry_ = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(entry_), 4);
  gtk_entry_set_alignment(GTK_ENTRY(entry_), 1);
  gtk_entry_set_max_length(GTK_ENTRY(entry_), 6);
  g_signal_connect(entry_, "activate", G_CALLBACK(+[](GtkEntry *entry, gpointer data) {
                     auto *app = static_cast<App *>(data);
                     app->set_page(std::atoi(gtk_entry_get_text(entry)) - 1);
                   }),
                   this);
  gtk_box_pack_start(GTK_BOX(toolbar_), entry_, FALSE, FALSE, 0);

  total_ = gtk_label_new("/ 0");
  gtk_box_pack_start(GTK_BOX(toolbar_), total_, FALSE, FALSE, 0);

  next_ = gtk_button_new_with_label("下一页");
  gtk_widget_set_can_focus(next_, FALSE);
  g_signal_connect(next_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
                     static_cast<App *>(data)->set_page(static_cast<App *>(data)->page_ + 1);
                   }),
                   this);
  gtk_box_pack_start(GTK_BOX(toolbar_), next_, FALSE, FALSE, 0);

  GtkWidget *zoom_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(zoom_box), "linked");
  gtk_box_pack_start(GTK_BOX(toolbar_), zoom_box, FALSE, FALSE, 8);
  for (double zoom : kZooms) {
    GtkWidget *button = gtk_button_new_with_label(zoom_label(zoom));
    gtk_widget_set_can_focus(button, FALSE);
    gtk_widget_set_tooltip_text(button, zoom_tooltip(zoom));
    gtk_style_context_add_class(gtk_widget_get_style_context(button), "zoom");
    gtk_box_pack_start(GTK_BOX(zoom_box), button, FALSE, FALSE, 0);
    g_signal_connect(button, "clicked", G_CALLBACK(on_zoom_clicked), this);
    zooms_.push_back({button, zoom});
  }
  mark_zoom();

  sample_ = gtk_button_new_with_label("示例");
  gtk_widget_set_can_focus(sample_, FALSE);
  g_signal_connect(sample_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
                     static_cast<App *>(data)->open_sample();
                   }),
                   this);
  gtk_box_pack_start(GTK_BOX(toolbar_), sample_, FALSE, FALSE, 0);

  open_ = gtk_button_new_with_label("打开");
  gtk_widget_set_can_focus(open_, FALSE);
  gtk_style_context_add_class(gtk_widget_get_style_context(open_), "open");
  g_signal_connect(open_, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
                     static_cast<App *>(data)->open_dialog();
                   }),
                   this);
  gtk_box_pack_start(GTK_BOX(toolbar_), open_, FALSE, FALSE, 0);

  status_ = gtk_label_new("打开一个 PDF，或先看四页示例。");
  gtk_label_set_xalign(GTK_LABEL(status_), 0);
  gtk_style_context_add_class(gtk_widget_get_style_context(status_), "status");
  gtk_box_pack_start(GTK_BOX(root), status_, FALSE, FALSE, 4);

  stack_ = gtk_stack_new();
  gtk_widget_set_hexpand(stack_, TRUE);
  gtk_widget_set_vexpand(stack_, TRUE);
  gtk_box_pack_start(GTK_BOX(root), stack_, TRUE, TRUE, 0);

  GtkWidget *empty_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(empty_box, TRUE);
  gtk_widget_set_vexpand(empty_box, TRUE);
  gtk_style_context_add_class(gtk_widget_get_style_context(empty_box), "desk");
  GtkWidget *empty = gtk_label_new(
      "打开一份 PDF\n\n把文件拖进窗口，或点击「打开」。\n可以上下翻页，放大到 150% 与 200%，或缩小到 75% 与 50%。");
  gtk_label_set_justify(GTK_LABEL(empty), GTK_JUSTIFY_CENTER);
  gtk_label_set_line_wrap(GTK_LABEL(empty), TRUE);
  gtk_label_set_width_chars(GTK_LABEL(empty), 28);
  gtk_widget_set_halign(empty, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(empty, GTK_ALIGN_CENTER);
  gtk_widget_set_hexpand(empty, TRUE);
  gtk_widget_set_vexpand(empty, TRUE);
  gtk_box_pack_start(GTK_BOX(empty_box), empty, TRUE, TRUE, 0);
  gtk_stack_add_named(GTK_STACK(stack_), empty_box, "empty");

  scrolled_ = gtk_scrolled_window_new(nullptr, nullptr);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled_), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_style_context_add_class(gtk_widget_get_style_context(scrolled_), "desk");
  g_signal_connect(scrolled_, "scroll-event", G_CALLBACK(on_scroll), this);
  g_signal_connect(scrolled_, "key-press-event", G_CALLBACK(on_key), this);
  gtk_stack_add_named(GTK_STACK(stack_), scrolled_, "view");

  pad_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(pad_, TRUE);
  gtk_widget_set_vexpand(pad_, TRUE);
  gtk_style_context_add_class(gtk_widget_get_style_context(pad_), "desk");
  gtk_container_add(GTK_CONTAINER(scrolled_), pad_);

  drawing_ = gtk_drawing_area_new();
  gtk_widget_set_halign(drawing_, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(drawing_, GTK_ALIGN_START);
  gtk_widget_set_margin_top(drawing_, 28);
  gtk_widget_set_margin_bottom(drawing_, 28);
  gtk_widget_set_can_focus(drawing_, TRUE);
  g_signal_connect(drawing_, "draw", G_CALLBACK(on_draw), this);
  g_signal_connect(drawing_, "key-press-event", G_CALLBACK(on_key), this);
  gtk_box_pack_start(GTK_BOX(pad_), drawing_, FALSE, FALSE, 0);

  static const GtkTargetEntry targets[] = {{const_cast<char *>("text/uri-list"), 0, 0}};
  gtk_drag_dest_set(window_, GTK_DEST_DEFAULT_ALL, targets, 1, GDK_ACTION_COPY);
  g_signal_connect(window_, "drag-data-received",
                   G_CALLBACK(+[](GtkWidget *, GdkDragContext *, gint, gint, GtkSelectionData *selection, guint,
                                  guint, gpointer data) {
                     gchar **uris = gtk_selection_data_get_uris(selection);
                     if (!uris) return;
                     auto *app = static_cast<App *>(data);
                     for (int index = 0; uris[index]; ++index) {
                       gchar *path = g_filename_from_uri(uris[index], nullptr, nullptr);
                       if (!path) continue;
                       const std::string file(path);
                       g_free(path);
                       if (!ends_with_pdf(file)) continue;
                       app->open_path(file);
                       break;
                     }
                     g_strfreev(uris);
                   }),
                   this);

  update_controls();
}

void App::open_dialog() {
  GtkWidget *dialog = gtk_file_chooser_dialog_new(
      "打开 PDF", GTK_WINDOW(window_), GTK_FILE_CHOOSER_ACTION_OPEN, "取消", GTK_RESPONSE_CANCEL, "打开",
      GTK_RESPONSE_ACCEPT, nullptr);
  GtkFileFilter *filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, "PDF");
  gtk_file_filter_add_pattern(filter, "*.pdf");
  gtk_file_filter_add_pattern(filter, "*.PDF");
  gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    gchar *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
    if (path) {
      open_path(path);
      g_free(path);
    }
  }
  gtk_widget_destroy(dialog);
}

void App::close_document() {
  if (!doc_) return;
  g_object_unref(doc_);
  doc_ = nullptr;
  if (surface_) {
    cairo_surface_destroy(surface_);
    surface_ = nullptr;
  }
  pages_ = 0;
  page_ = 0;
  path_.clear();
  gtk_window_set_title(GTK_WINDOW(window_), "纸间");
  gtk_stack_set_visible_child_name(GTK_STACK(stack_), "empty");
  set_status("打开一个 PDF，或先看四页示例。", false);
  update_controls();
  schedule_layout();
}

void App::open_sample() {
  const std::string path = find_sample();
  if (path.empty()) {
    show_error("示例文件没有找到。");
    return;
  }
  open_path(path);
}

bool App::open_path(const std::string &path) {
  GError *error = nullptr;
  gchar *uri = g_filename_to_uri(path.c_str(), nullptr, &error);
  if (!uri) {
    const std::string message = error ? error->message : "无法打开这个路径。";
    if (error) g_error_free(error);
    show_error(message);
    return false;
  }
  PopplerDocument *document = poppler_document_new_from_file(uri, nullptr, &error);
  g_free(uri);
  if (!document) {
    const std::string message = message_for(error);
    if (error) g_error_free(error);
    show_error(message);
    return false;
  }
  const int pages = poppler_document_get_n_pages(document);
  if (pages <= 0) {
    g_object_unref(document);
    show_error("这份 PDF 没有页面。");
    return false;
  }
  if (doc_) g_object_unref(doc_);
  doc_ = document;
  pages_ = pages;
  page_ = 0;
  path_ = path;
  scroll_top_ = true;
  have_ratio_ = false;
  gtk_stack_set_visible_child_name(GTK_STACK(stack_), "view");
  gtk_window_set_title(GTK_WINDOW(window_), ("纸间 — " + basename_of(path)).c_str());
  render_page();
  update_controls();
  set_status(kHint, false);
  gtk_widget_grab_focus(drawing_);
  schedule_layout();
  return true;
}

void App::set_page(int page) {
  if (!doc_) return;
  const int next = std::clamp(page, 0, pages_ - 1);
  if (next == page_) return;
  page_ = next;
  scroll_top_ = true;
  have_ratio_ = false;
  render_page();
  update_controls();
  schedule_layout();
}

void App::set_zoom(double zoom) {
  if (!doc_ || zoom == zoom_) return;
  capture_scroll();
  zoom_ = zoom;
  scroll_top_ = false;
  mark_zoom();
  render_page();
  update_controls();
  schedule_layout();
}

void App::render_page() {
  if (surface_) {
    cairo_surface_destroy(surface_);
    surface_ = nullptr;
  }
  if (!doc_) return;
  PopplerPage *page = poppler_document_get_page(doc_, page_);
  if (!page) return;
  double width = 0;
  double height = 0;
  poppler_page_get_size(page, &width, &height);
  const int scale = std::max(1, gtk_widget_get_scale_factor(drawing_));
  int pixels_w = std::max(1, static_cast<int>(std::lround(width * zoom_)));
  int pixels_h = std::max(1, static_cast<int>(std::lround(height * zoom_)));
  double render_zoom = zoom_;
  const int long_side = std::max(pixels_w, pixels_h) * scale;
  if (long_side > 8192) {
    render_zoom *= 8192.0 / static_cast<double>(long_side);
  }
  const int bitmap_w = std::max(1, static_cast<int>(std::lround(width * render_zoom * scale)));
  const int bitmap_h = std::max(1, static_cast<int>(std::lround(height * render_zoom * scale)));
  surface_ = cairo_image_surface_create(CAIRO_FORMAT_RGB24, bitmap_w, bitmap_h);
  cairo_surface_set_device_scale(surface_, static_cast<double>(bitmap_w) / pixels_w,
                                 static_cast<double>(bitmap_h) / pixels_h);
  cairo_t *cr = cairo_create(surface_);
  cairo_set_source_rgb(cr, 1, 1, 1);
  cairo_paint(cr);
  cairo_scale(cr, render_zoom, render_zoom);
  poppler_page_render(page, cr);
  cairo_destroy(cr);
  g_object_unref(page);
  gtk_widget_set_size_request(drawing_, pixels_w, pixels_h);
  gtk_widget_queue_draw(drawing_);
}

void App::mark_zoom() {
  for (const ZoomButton &item : zooms_) {
    GtkStyleContext *context = gtk_widget_get_style_context(item.widget);
    if (item.zoom == zoom_) {
      gtk_style_context_add_class(context, "on");
    } else {
      gtk_style_context_remove_class(context, "on");
    }
  }
}

void App::update_controls() {
  const bool ready = doc_ != nullptr;
  gtk_widget_set_sensitive(prev_, ready && page_ > 0);
  gtk_widget_set_sensitive(next_, ready && page_ + 1 < pages_);
  gtk_widget_set_sensitive(entry_, ready);
  for (const ZoomButton &item : zooms_) gtk_widget_set_sensitive(item.widget, ready);
  if (close_item_) gtk_widget_set_sensitive(close_item_, ready);
  gtk_entry_set_text(GTK_ENTRY(entry_), ready ? std::to_string(page_ + 1).c_str() : "");
  gtk_label_set_text(GTK_LABEL(total_), (std::string("/ ") + std::to_string(pages_)).c_str());
  gtk_label_set_text(GTK_LABEL(filename_), ready ? basename_of(path_).c_str() : "尚未打开文件");
}

void App::set_status(const std::string &text, bool error) {
  gtk_label_set_text(GTK_LABEL(status_), text.c_str());
  GtkStyleContext *context = gtk_widget_get_style_context(status_);
  if (error) {
    gtk_style_context_add_class(context, "error");
  } else {
    gtk_style_context_remove_class(context, "error");
  }
}

void App::show_error(const std::string &text) {
  set_status(text, true);
  if (cmd_) {
    std::cout << "error " << text << std::endl;
    trace();
    return;
  }
  GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(window_), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
                                             GTK_BUTTONS_CLOSE, "%s", text.c_str());
  gtk_dialog_run(GTK_DIALOG(dialog));
  gtk_widget_destroy(dialog);
}

void App::capture_scroll() {
  if (!scrolled_) return;
  auto *vertical = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled_));
  auto *horizontal = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scrolled_));
  const double v_range = gtk_adjustment_get_upper(vertical) - gtk_adjustment_get_page_size(vertical);
  const double h_range = gtk_adjustment_get_upper(horizontal) - gtk_adjustment_get_page_size(horizontal);
  v_ratio_ = v_range > 1 ? gtk_adjustment_get_value(vertical) / v_range : 0;
  h_ratio_ = h_range > 1 ? gtk_adjustment_get_value(horizontal) / h_range : 0;
  have_ratio_ = true;
}

void App::apply_scroll() {
  if (!scrolled_) return;
  auto *vertical = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled_));
  auto *horizontal = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scrolled_));
  if (scroll_top_) {
    gtk_adjustment_set_value(vertical, gtk_adjustment_get_lower(vertical));
    gtk_adjustment_set_value(horizontal, gtk_adjustment_get_lower(horizontal));
    scroll_top_ = false;
    have_ratio_ = false;
    return;
  }
  if (!have_ratio_) return;
  const double v_range = std::max(0.0, gtk_adjustment_get_upper(vertical) - gtk_adjustment_get_page_size(vertical));
  const double h_range =
      std::max(0.0, gtk_adjustment_get_upper(horizontal) - gtk_adjustment_get_page_size(horizontal));
  gtk_adjustment_set_value(vertical, std::clamp(v_ratio_, 0.0, 1.0) * v_range);
  gtk_adjustment_set_value(horizontal, std::clamp(h_ratio_, 0.0, 1.0) * h_range);
  have_ratio_ = false;
}

void App::schedule_layout() {
  if (layout_idle_ != 0) return;
  layout_idle_ = g_idle_add(on_layout, this);
}

void App::trace() {
  if (!cmd_) return;
  double scroll = 0;
  if (scrolled_) {
    scroll = gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled_)));
  }
  std::cout << "state page=" << (doc_ ? page_ + 1 : 0) << " pages=" << pages_ << " zoom=" << zoom_
            << " scroll=" << scroll << std::endl;
  auto print_button = [&](const char *name, GtkWidget *widget, double zoom) {
    if (!gtk_widget_get_realized(widget)) return;
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    int x = 0;
    int y = 0;
    gtk_widget_translate_coordinates(widget, window_, 0, 0, &x, &y);
    std::cout << "button " << name << " " << zoom << " " << x << " " << y << " " << allocation.width << " "
              << allocation.height << std::endl;
  };
  print_button("prev", prev_, 0);
  print_button("next", next_, 0);
  print_button("open", open_, 0);
  print_button("sample", sample_, 0);
  for (const ZoomButton &item : zooms_) print_button("zoom", item.widget, item.zoom);
}

void App::save_shot(const std::string &path) {
  GdkWindow *gdk_window = gtk_widget_get_window(window_);
  if (!gdk_window) return;
  const int width = gtk_widget_get_allocated_width(window_);
  const int height = gtk_widget_get_allocated_height(window_);
  GdkPixbuf *pixbuf = gdk_pixbuf_get_from_window(gdk_window, 0, 0, width, height);
  if (!pixbuf) return;
  GError *error = nullptr;
  gdk_pixbuf_save(pixbuf, path.c_str(), "png", &error, nullptr);
  g_object_unref(pixbuf);
  if (error) {
    std::cerr << error->message << std::endl;
    g_error_free(error);
    return;
  }
  std::cout << "shot " << path << std::endl;
}

void App::command(const std::string &line) {
  if (line == "quit") {
    gtk_widget_destroy(window_);
    return;
  }
  if (line == "next") {
    set_page(page_ + 1);
  } else if (line == "prev") {
    set_page(page_ - 1);
  } else if (line == "first") {
    set_page(0);
  } else if (line == "last") {
    set_page(pages_ - 1);
  } else if (line == "sample") {
    open_sample();
  } else if (line.rfind("zoom ", 0) == 0) {
    set_zoom(std::atof(line.c_str() + 5));
  } else if (line.rfind("page ", 0) == 0) {
    set_page(std::atoi(line.c_str() + 5) - 1);
  } else if (line.rfind("open ", 0) == 0) {
    open_path(line.substr(5));
  } else if (line.rfind("shot ", 0) == 0) {
    pending_shot_ = line.substr(5);
    schedule_layout();
  } else if (line.rfind("render ", 0) == 0) {
    if (surface_) {
      const std::string path = line.substr(7);
      cairo_surface_write_to_png(surface_, path.c_str());
      std::cout << "render " << cairo_image_surface_get_width(surface_) << " "
                << cairo_image_surface_get_height(surface_) << std::endl;
    }
  } else if (line == "state") {
    schedule_layout();
  }
}

void App::watch_commands() {
  GIOChannel *channel = g_io_channel_unix_new(STDIN_FILENO);
  g_io_channel_set_encoding(channel, nullptr, nullptr);
  g_io_channel_set_flags(channel, G_IO_FLAG_NONBLOCK, nullptr);
  g_io_add_watch(channel, static_cast<GIOCondition>(G_IO_IN | G_IO_HUP), on_command, this);
  g_io_channel_unref(channel);
}

std::string App::find_sample() const {
  const std::string exe = executable_dir();
  const std::vector<std::filesystem::path> candidates = {
      std::filesystem::path(exe) / "samples" / "sample.pdf",
      std::filesystem::path(exe) / ".." / "samples" / "sample.pdf",
      std::filesystem::path("samples") / "sample.pdf",
      std::filesystem::path("pdf-reader") / "samples" / "sample.pdf",
  };
  for (const auto &candidate : candidates) {
    std::error_code error;
    if (std::filesystem::is_regular_file(candidate, error)) return candidate.string();
  }
  return {};
}

bool App::focused_on_entry() const {
  return gtk_window_get_focus(GTK_WINDOW(window_)) == entry_;
}

int App::run(int argc, char **argv) {
  cmd_ = std::getenv("ZHIJIAN_CMD") != nullptr;
  gtk_init(&argc, &argv);
  build_ui();
  gtk_widget_show_all(window_);

  std::string initial;
  bool sample = false;
  for (int index = 1; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument == "--sample") {
      sample = true;
    } else if (!argument.empty() && argument[0] != '-') {
      initial = argument;
    }
  }
  if (!initial.empty()) {
    open_path(initial);
  } else if (sample) {
    open_sample();
  }
  if (cmd_) {
    watch_commands();
    std::cout << "ready" << std::endl;
    schedule_layout();
  }
  gtk_main();
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  App app;
  return app.run(argc, argv);
}
