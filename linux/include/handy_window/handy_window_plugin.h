#ifndef FLUTTER_PLUGIN_HANDY_WINDOW_PLUGIN_H_
#define FLUTTER_PLUGIN_HANDY_WINDOW_PLUGIN_H_

#include <flutter_linux/flutter_linux.h>
#include <stdint.h>

G_BEGIN_DECLS

#ifdef FLUTTER_PLUGIN_IMPL
#define FLUTTER_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FLUTTER_PLUGIN_EXPORT
#endif

typedef struct {
  double top_left;
  double top_right;
  double bottom_left;
  double bottom_right;
} HandyWindowBorderRadius;

FLUTTER_PLUGIN_EXPORT void handy_window_plugin_register_with_registrar(
    FlPluginRegistrar* registrar);

FLUTTER_PLUGIN_EXPORT HandyWindowBorderRadius
handy_window_get_border_radius(int64_t view_id);

G_END_DECLS

#endif  // FLUTTER_PLUGIN_HANDY_WINDOW_PLUGIN_H_
