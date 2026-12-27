#include "include/handy_window/handy_window_plugin.h"

#ifdef HAVE_LIBHANDY

#include <flutter_linux/flutter_linux.h>
#include <gtk/gtk.h>
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif
#include <handy.h>

#include <functional>
#include <unordered_map>

#include "handy_settings.h"

#ifndef USE_LIBHANDY
#define _HANDY_INSIDE
#include "hdy-window-mixin-private.h"
#undef _HANDY_INSIDE

class HdyScopeGuard {
 public:
  HdyScopeGuard(std::function<void()>&& func) : func(std::move(func)) {}
  ~HdyScopeGuard() { func(); }
  std::function<void()> func;
};

#define IS_REENTRY(object) g_object_get_data(G_OBJECT(object), __func__)
#define GUARD_REENTRY(object)                                           \
  HdyScopeGuard guard(                                                  \
      [=] { g_object_set_data(G_OBJECT(object), __func__, nullptr); }); \
  g_object_set_data(G_OBJECT(object), __func__, gpointer(__func__))

static HdyWindowMixin* get_window_mixin(gpointer object) {
  return HDY_WINDOW_MIXIN(
      g_object_get_data(G_OBJECT(object), "hdy_window_mixin"));
}

static void set_window_mixin(gpointer object, HdyWindowMixin* mixin) {
  g_object_set_data(G_OBJECT(object), "hdy_window_mixin", mixin);
}

static void (*gtk_window_finalize)(GObject*) = nullptr;
static gboolean (*gtk_window_draw)(GtkWidget*, cairo_t*) = nullptr;
static void (*gtk_window_destroy)(GtkWidget*) = nullptr;
static void (*gtk_window_add)(GtkContainer*, GtkWidget*) = nullptr;
static void (*gtk_window_remove)(GtkContainer*, GtkWidget*) = nullptr;
static void (*gtk_window_forall)(GtkContainer*, gboolean, GtkCallback,
                                 gpointer) = nullptr;

static void hdy_window_add(GtkContainer* container, GtkWidget* widget) {
  if (IS_REENTRY(container)) {
    gtk_window_add(container, widget);
  } else {
    GUARD_REENTRY(container);
    hdy_window_mixin_add(get_window_mixin(container), widget);
  }
}

static void hdy_window_remove(GtkContainer* container, GtkWidget* widget) {
  if (IS_REENTRY(container)) {
    gtk_window_remove(container, widget);
  } else {
    GUARD_REENTRY(container);
    hdy_window_mixin_remove(get_window_mixin(container), widget);
  }
}

static void hdy_window_forall(GtkContainer* container,
                              gboolean include_internals, GtkCallback callback,
                              gpointer callback_data) {
  if (IS_REENTRY(container)) {
    gtk_window_forall(container, include_internals, callback, callback_data);
  } else {
    GUARD_REENTRY(container);
    hdy_window_mixin_forall(get_window_mixin(container), include_internals,
                            callback, callback_data);
  }
}

static gboolean hdy_window_draw(GtkWidget* widget, cairo_t* cr) {
  // Only bypass mixin when fullscreen/maximized to prevent recursion,
  // because hdy_window_mixin_draw calls original draw in these cases.
  GtkWindow* window = GTK_WINDOW(widget);
  if (gtk_window_is_maximized(window) ||
      (gdk_window_get_state(gtk_widget_get_window(widget)) &
       GDK_WINDOW_STATE_FULLSCREEN)) {
    return gtk_window_draw(widget, cr);
  }
  return hdy_window_mixin_draw(get_window_mixin(widget), cr);
}

static void hdy_window_destroy(GtkWidget* widget) {
  if (IS_REENTRY(widget)) {
    gtk_window_destroy(widget);
  } else {
    GUARD_REENTRY(widget);
    hdy_window_mixin_destroy(get_window_mixin(widget));
  }
}

static void hdy_window_finalize(GObject* object) {
  g_object_unref(G_OBJECT(get_window_mixin(object)));
  gtk_window_finalize(object);
}

static void copy_header_bar(HdyHeaderBar* hdy_header_bar,
                            GtkHeaderBar* gtk_header_bar) {
  hdy_header_bar_set_title(hdy_header_bar,
                           gtk_header_bar_get_title(gtk_header_bar));
  hdy_header_bar_set_show_close_button(
      hdy_header_bar, gtk_header_bar_get_show_close_button(gtk_header_bar));
  hdy_header_bar_set_decoration_layout(
      hdy_header_bar, gtk_header_bar_get_decoration_layout(gtk_header_bar));
}

static void update_header_bar_title(GtkWindow* window, GParamSpec*,
                                    gpointer user_data) {
  GtkWidget* header_bar = GTK_WIDGET(user_data);
  const gchar* title = gtk_window_get_title(window);
  hdy_header_bar_set_title(HDY_HEADER_BAR(header_bar), title);
}

static void update_header_bar_buttons(GtkWindow* window, GParamSpec*,
                                      gpointer user_data) {
  GtkWidget* header_bar = GTK_WIDGET(user_data);
  gboolean deletable = gtk_window_get_deletable(window);
  hdy_header_bar_set_show_close_button(HDY_HEADER_BAR(header_bar), deletable);
}

static void print_warning(const gchar* title, const gchar* before,
                          const gchar* after) {
  g_warning(
      "%s. In `linux/my_application.cc`, change `my_application_activate()` to "
      "call `%s` after calling `%s`.",
      title, after, before);
}

static gboolean sanity_check_window(GtkWidget* window) {
  if (!GTK_IS_WINDOW(window)) {
    print_warning("FlView must be added to GtkWindow",
                  "gtk_container_add(window, view)",
                  "fl_register_plugins(view)");
    return false;
  }
  if (gtk_widget_is_visible(window)) {
    print_warning("GtkWindow must be shown AFTER registering plugins",
                  "fl_register_plugins(view)", "gtk_widget_show(window)");
    return false;
  }
  return true;
}

static gboolean sanity_check_view(FlView* view) {
  if (gtk_widget_get_realized(GTK_WIDGET(view))) {
    print_warning("FlView must be realized AFTER registering plugins",
                  "fl_register_plugins(view)", "gtk_widget_realize(view)");
    return false;
  }
  return true;
}
#endif  // USE_LIBHANDY

static gboolean use_csd(GtkWidget* window) {
  // the screen must be composited and support alpha visuals for the shadow
  GdkScreen* screen = gtk_window_get_screen(GTK_WINDOW(window));
  if (!gdk_screen_is_composited(screen) ||
      !gdk_screen_get_rgba_visual(screen)) {
    return false;
  }

  // An explicit GTK_CSD takes precedence over the compositor's preference.
  const gchar* gtk_csd = g_getenv("GTK_CSD");
  if (gtk_csd != nullptr) {
    return g_strcmp0(gtk_csd, "1") == 0;
  }

#ifdef GDK_WINDOWING_WAYLAND
  GdkDisplay* display = gdk_screen_get_display(screen);
  if (GDK_IS_WAYLAND_DISPLAY(display) &&
      gdk_wayland_display_prefers_ssd(display)) {
    return false;
  }
#endif

  return true;
}

static void load_css(HandySettings* settings) {
  GdkScreen* screen = gdk_screen_get_default();
  gpointer css_provider =
      g_object_get_data(G_OBJECT(screen), "_handy_window_css_provider_");

  if (css_provider == nullptr) {
    css_provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_screen(
        screen, GTK_STYLE_PROVIDER(css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_set_data_full(G_OBJECT(screen), "_handy_window_css_provider_",
                           css_provider, g_object_unref);
  }

  HandyColorScheme color_scheme = handy_settings_get_color_scheme(settings);

  g_autoptr(GError) error = nullptr;
  g_autofree gchar* exe_path = g_file_read_link("/proc/self/exe", &error);
  g_autofree gchar* app_path = g_path_get_dirname(exe_path);
  const gchar* asset_path = "data/flutter_assets/packages/handy_window/assets";
  const gchar* css_file = color_scheme == HANDY_COLOR_SCHEME_DARK
                              ? "handy-window-dark.css"
                              : "handy-window.css";
  g_autofree gchar* css_path =
      g_build_filename(app_path, asset_path, css_file, nullptr);
  if (!gtk_css_provider_load_from_path(GTK_CSS_PROVIDER(css_provider), css_path,
                                       &error)) {
    g_warning("%s: %s", css_path, error->message);
  }
}

static gboolean is_wayland_display(GtkWidget* widget) {
#ifdef GDK_WINDOWING_WAYLAND
  GdkDisplay* display = gtk_widget_get_display(widget);
  return display != nullptr && GDK_IS_WAYLAND_DISPLAY(display);
#else
  (void)widget;
  return FALSE;
#endif
}

static bool border_radius_equals(const HandyWindowBorderRadius& a,
                                 const HandyWindowBorderRadius& b) {
  return a.top_left == b.top_left && a.top_right == b.top_right &&
         a.bottom_left == b.bottom_left && a.bottom_right == b.bottom_right;
}

static GMutex g_radii_mutex;
static std::unordered_map<int64_t, HandyWindowBorderRadius> g_view_radii;

struct HandyWindowData {
  GtkWidget* window = nullptr;
  GtkWidget* header_bar = nullptr;
  int64_t view_id = 0;
  FlMethodChannel* channel = nullptr;
  HandyWindowBorderRadius radii = {0.0, 0.0, 0.0, 0.0};
  bool initialized = false;

  gulong window_state_handler = 0;
  gulong style_updated_handler = 0;
  gulong decorated_handler = 0;
  gulong window_destroy_handler = 0;
  gulong header_bar_visible_handler = 0;
};

static HandyWindowBorderRadius compute_border_radius(GtkWidget* window,
                                                     GtkWidget* header_bar) {
  HandyWindowBorderRadius zero = {0.0, 0.0, 0.0, 0.0};

  if (window == nullptr || !is_wayland_display(window) || !use_csd(window)) {
    return zero;
  }

  GtkWindow* gtk_window = GTK_WINDOW(window);
  GtkStyleContext* context = gtk_widget_get_style_context(window);
  if (!gtk_window_get_decorated(gtk_window) ||
      gtk_window_is_maximized(gtk_window) ||
      gtk_style_context_has_class(context, "solid-csd")) {
    return zero;
  }

  GdkWindow* gdk_window = gtk_widget_get_window(window);
  if (gdk_window != nullptr) {
    GdkWindowState unrounded_states = static_cast<GdkWindowState>(
        GDK_WINDOW_STATE_MAXIMIZED | GDK_WINDOW_STATE_FULLSCREEN |
        GDK_WINDOW_STATE_TILED
#if GTK_CHECK_VERSION(3, 22, 23)
        | GDK_WINDOW_STATE_TOP_TILED | GDK_WINDOW_STATE_RIGHT_TILED |
        GDK_WINDOW_STATE_BOTTOM_TILED | GDK_WINDOW_STATE_LEFT_TILED
#endif
    );
    if (gdk_window_get_state(gdk_window) & unrounded_states) {
      return zero;
    }
  }

  gint radius = 0;
  gtk_style_context_get(context, gtk_style_context_get_state(context),
                        GTK_STYLE_PROPERTY_BORDER_RADIUS, &radius, nullptr);
  if (radius <= 0) {
    return zero;
  }

  bool has_header_bar =
      header_bar != nullptr && gtk_widget_get_visible(header_bar);
  double bottom = static_cast<double>(radius);
  double top = has_header_bar ? 0.0 : bottom;
  return {top, top, bottom, bottom};
}

static FlValue* border_radius_to_fl_value(
    int64_t view_id, const HandyWindowBorderRadius& radii) {
  FlValue* map = fl_value_new_map();
  fl_value_set_string_take(map, "viewId", fl_value_new_int(view_id));
  fl_value_set_string_take(map, "topLeft", fl_value_new_float(radii.top_left));
  fl_value_set_string_take(map, "topRight",
                           fl_value_new_float(radii.top_right));
  fl_value_set_string_take(map, "bottomLeft",
                           fl_value_new_float(radii.bottom_left));
  fl_value_set_string_take(map, "bottomRight",
                           fl_value_new_float(radii.bottom_right));
  return map;
}

static void update_border_radius(HandyWindowData* data, bool notify) {
  if (data == nullptr || data->window == nullptr) {
    return;
  }

  HandyWindowBorderRadius radii =
      compute_border_radius(data->window, data->header_bar);

  if (data->initialized && border_radius_equals(data->radii, radii)) {
    return;
  }

  data->radii = radii;
  data->initialized = true;

  g_mutex_lock(&g_radii_mutex);
  g_view_radii[data->view_id] = radii;
  g_mutex_unlock(&g_radii_mutex);

  if (notify && data->channel != nullptr) {
    g_autoptr(FlValue) args = border_radius_to_fl_value(data->view_id, radii);
    fl_method_channel_invoke_method(data->channel, "borderRadiusChanged", args,
                                    nullptr, nullptr, nullptr);
  }
}

static gboolean on_window_state_event(GtkWidget*, GdkEventWindowState*,
                                      gpointer user_data) {
  update_border_radius(static_cast<HandyWindowData*>(user_data), true);
  return GDK_EVENT_PROPAGATE;
}

static void on_window_style_updated(GtkWidget*, gpointer user_data) {
  update_border_radius(static_cast<HandyWindowData*>(user_data), true);
}

static void on_window_decorated_notify(GObject*, GParamSpec*,
                                       gpointer user_data) {
  update_border_radius(static_cast<HandyWindowData*>(user_data), true);
}

static void on_header_bar_visible_notify(GObject*, GParamSpec*,
                                         gpointer user_data) {
  update_border_radius(static_cast<HandyWindowData*>(user_data), true);
}

static void disconnect_window_signals(HandyWindowData* data) {
  if (data->header_bar != nullptr) {
    if (data->header_bar_visible_handler != 0) {
      g_signal_handler_disconnect(data->header_bar,
                                  data->header_bar_visible_handler);
      data->header_bar_visible_handler = 0;
    }
    data->header_bar = nullptr;
  }
  if (data->window != nullptr) {
    if (data->window_state_handler != 0) {
      g_signal_handler_disconnect(data->window, data->window_state_handler);
      data->window_state_handler = 0;
    }
    if (data->style_updated_handler != 0) {
      g_signal_handler_disconnect(data->window, data->style_updated_handler);
      data->style_updated_handler = 0;
    }
    if (data->decorated_handler != 0) {
      g_signal_handler_disconnect(data->window, data->decorated_handler);
      data->decorated_handler = 0;
    }
    if (data->window_destroy_handler != 0) {
      g_signal_handler_disconnect(data->window, data->window_destroy_handler);
      data->window_destroy_handler = 0;
    }
    data->window = nullptr;
  }
}

static void on_window_destroy(GtkWidget*, gpointer user_data) {
  HandyWindowData* data = static_cast<HandyWindowData*>(user_data);
  disconnect_window_signals(data);
}

static void handy_window_data_free(gpointer ptr) {
  HandyWindowData* data = static_cast<HandyWindowData*>(ptr);
  disconnect_window_signals(data);
  g_mutex_lock(&g_radii_mutex);
  g_view_radii.erase(data->view_id);
  g_mutex_unlock(&g_radii_mutex);
  g_clear_object(&data->channel);
  delete data;
}

static void method_call_cb(FlMethodChannel*, FlMethodCall* method_call,
                           gpointer user_data) {
  HandyWindowData* data = static_cast<HandyWindowData*>(user_data);
  const gchar* method = fl_method_call_get_name(method_call);

  g_autoptr(FlMethodResponse) response = nullptr;
  if (g_strcmp0(method, "getBorderRadius") == 0) {
    update_border_radius(data, false);
    g_autoptr(FlValue) result =
        border_radius_to_fl_value(data->view_id, data->radii);
    response = FL_METHOD_RESPONSE(fl_method_success_response_new(result));
  } else {
    response = FL_METHOD_RESPONSE(fl_method_not_implemented_response_new());
  }

  fl_method_call_respond(method_call, response, nullptr);
}

static void setup_border_radius_tracking(GtkWidget* window, FlView* view,
                                         GtkWidget* header_bar,
                                         FlPluginRegistrar* registrar) {
  auto* data = new HandyWindowData();
  data->window = window;
  data->header_bar = header_bar;
  data->view_id = fl_view_get_id(view);

  g_autoptr(FlStandardMethodCodec) codec = fl_standard_method_codec_new();
  data->channel = fl_method_channel_new(
      fl_plugin_registrar_get_messenger(registrar), "handy_window",
      FL_METHOD_CODEC(codec));
  fl_method_channel_set_method_call_handler(data->channel, method_call_cb, data,
                                            nullptr);

  if (is_wayland_display(window)) {
    data->window_state_handler = g_signal_connect_after(
        window, "window-state-event", G_CALLBACK(on_window_state_event), data);
    data->style_updated_handler = g_signal_connect_after(
        window, "style-updated", G_CALLBACK(on_window_style_updated), data);
    data->decorated_handler = g_signal_connect_after(
        window, "notify::decorated", G_CALLBACK(on_window_decorated_notify),
        data);
    data->window_destroy_handler = g_signal_connect(
        window, "destroy", G_CALLBACK(on_window_destroy), data);
    if (header_bar != nullptr) {
      data->header_bar_visible_handler = g_signal_connect_after(
          header_bar, "notify::visible",
          G_CALLBACK(on_header_bar_visible_notify), data);
    }
  }

  // Pre-populate the FFI cache synchronously before frame 1.
  update_border_radius(data, false);

  g_object_set_data_full(G_OBJECT(view), "handy_window_data", data,
                         handy_window_data_free);
}

static void setup_handy_window(FlView* view, FlPluginRegistrar* registrar) {
  GtkWidget* window = gtk_widget_get_toplevel(GTK_WIDGET(view));

  if (!use_csd(window)) {
    return;
  }

  GtkWidget* header_bar = nullptr;
#ifndef USE_LIBHANDY
  if (!sanity_check_window(window) || !sanity_check_view(view)) {
    g_warning(
        "Setting up a Handy window failed. A normal GTK window will be used "
        "instead. See README.md for more detailed instructions.");
    return;
  }

  // titlebar
  GtkWidget* titlebar = gtk_window_get_titlebar(GTK_WINDOW(window));
  const gchar* title = gtk_window_get_title(GTK_WINDOW(window));
  if (GTK_IS_HEADER_BAR(titlebar)) {
    header_bar = hdy_header_bar_new();
    copy_header_bar(HDY_HEADER_BAR(header_bar), GTK_HEADER_BAR(titlebar));
    gtk_window_set_titlebar(GTK_WINDOW(window), nullptr);
  } else if (title != nullptr) {
    header_bar = hdy_header_bar_new();
    hdy_header_bar_set_title(HDY_HEADER_BAR(header_bar), title);
    hdy_header_bar_set_show_close_button(HDY_HEADER_BAR(header_bar), TRUE);
  }
  if (header_bar != nullptr) {
    g_signal_connect(G_OBJECT(window), "notify::title",
                     G_CALLBACK(update_header_bar_title), header_bar);
    g_signal_connect(G_OBJECT(window), "notify::deletable",
                     G_CALLBACK(update_header_bar_buttons), header_bar);
  }

  // view
  gtk_widget_hide(GTK_WIDGET(view));
  g_object_ref(G_OBJECT(view));
  gtk_container_remove(GTK_CONTAINER(window), GTK_WIDGET(view));

  // mixin
  hdy_init();
  HdyWindowMixin* mixin =
      hdy_window_mixin_new(GTK_WINDOW(window), GTK_WINDOW_GET_CLASS(window));
  set_window_mixin(window, mixin);

  // member functions
  GObjectClass* object_class = G_OBJECT_GET_CLASS(window);
  GtkWidgetClass* widget_class = GTK_WIDGET_GET_CLASS(window);
  GtkContainerClass* container_class = GTK_CONTAINER_GET_CLASS(window);
  // original
  gtk_window_finalize = object_class->finalize;
  gtk_window_draw = widget_class->draw;
  gtk_window_destroy = widget_class->destroy;
  gtk_window_add = container_class->add;
  gtk_window_remove = container_class->remove;
  gtk_window_forall = container_class->forall;
  // override
  object_class->finalize = hdy_window_finalize;
  widget_class->draw = hdy_window_draw;
  widget_class->destroy = hdy_window_destroy;
  container_class->add = hdy_window_add;
  container_class->remove = hdy_window_remove;
  container_class->forall = hdy_window_forall;

  // layout
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_container_add(GTK_CONTAINER(window), GTK_WIDGET(box));
  if (header_bar != nullptr) {
    gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(header_bar), false, true, 0);
  }
  gtk_box_pack_end(GTK_BOX(box), GTK_WIDGET(view), true, true, 0);

  if (is_wayland_display(window)) {
    // Avoid painting an opaque black GTK background behind the Wayland
    // subsurface (which would cause a dark fringe at anti-aliased corners and
    // extra Cairo fill work).
    GdkRGBA transparent = {0.0, 0.0, 0.0, 0.0};
    fl_view_set_background_color(view, &transparent);
  }

  gtk_widget_show(window);
  gtk_widget_show(box);
  if (header_bar != nullptr) {
    gtk_widget_show(header_bar);
  }
  gtk_widget_show(GTK_WIDGET(view));
#else
  if (is_wayland_display(window)) {
    GdkRGBA transparent = {0.0, 0.0, 0.0, 0.0};
    fl_view_set_background_color(view, &transparent);
  }
#endif  // USE_LIBHANDY

  // css
  HandySettings* settings = handy_settings_new();
  load_css(settings);
  g_signal_connect_object(settings, "changed", G_CALLBACK(load_css), settings,
                          G_CONNECT_SWAPPED);

  setup_border_radius_tracking(window, view, header_bar, registrar);
}

void handy_window_plugin_register_with_registrar(FlPluginRegistrar* registrar) {
  FlView* view = fl_plugin_registrar_get_view(registrar);
  setup_handy_window(view, registrar);
}

HandyWindowBorderRadius handy_window_get_border_radius(int64_t view_id) {
  g_mutex_lock(&g_radii_mutex);
  auto it = g_view_radii.find(view_id);
  HandyWindowBorderRadius result =
      (it != g_view_radii.end()) ? it->second
                                 : HandyWindowBorderRadius{0.0, 0.0, 0.0, 0.0};
  g_mutex_unlock(&g_radii_mutex);
  return result;
}
#else
void handy_window_plugin_register_with_registrar(FlPluginRegistrar*) {}

HandyWindowBorderRadius handy_window_get_border_radius(int64_t) {
  return {0.0, 0.0, 0.0, 0.0};
}
#endif
