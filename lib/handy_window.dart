/// # Handy Window
///
/// This package enhances the looks of Flutter applications on Linux by providing
/// modern-looking [Handy](https://gitlab.gnome.org/GNOME/libhandy) windows with
/// rounded bottom corners.
///
/// | Handy window | Flutter window |
/// |---|---|
/// | <img src="https://raw.githubusercontent.com/ubuntu-flutter-community/handy_window/main/images/handy-window.png" width="430"/> | <img src="https://raw.githubusercontent.com/ubuntu-flutter-community/handy_window/main/images/flutter-window.png" width="400"/> |
///
/// ## Usage
///
/// Add the dependency to `pubspec.yaml`:
/// ```yaml
/// dependencies:
///   handy_window:
/// ```
///
/// Wrap your app content with [HandyWindow] (or pass [HandyWindow.builder] to
/// `MaterialApp.builder`) so rounded corners are applied on Wayland with
/// Flutter 3.50+ (`FlViewRendererSubsurface`):
///
/// ```dart
/// MaterialApp(
///   builder: HandyWindow.builder,
///   home: const MyHomePage(),
/// )
/// ```
///
/// Modify `linux/runner/my_application.cc` (or `linux/my_application.cc`) to
/// register plugins before showing the Flutter view. See README.md for details.
library;

import 'dart:ffi' hide Size;
import 'dart:math' as math;

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';

final class _HandyWindowBorderRadius extends Struct {
  @Double()
  external double topLeft;

  @Double()
  external double topRight;

  @Double()
  external double bottomLeft;

  @Double()
  external double bottomRight;
}

typedef _GetBorderRadiusNative =
    _HandyWindowBorderRadius Function(Int64 viewId);
typedef _GetBorderRadiusDart = _HandyWindowBorderRadius Function(int viewId);

class _HandyWindowBinding {
  static const MethodChannel _channel = MethodChannel('handy_window');
  static bool _channelInitialized = false;
  static bool _ffiLookedUp = false;
  static _GetBorderRadiusDart? _getBorderRadiusFfi;

  static final Map<int, Set<ValueChanged<BorderRadius>>> _listeners = {};

  static BorderRadius getBorderRadius(int viewId) {
    if (!_ffiLookedUp) {
      _ffiLookedUp = true;
      try {
        final lib = DynamicLibrary.process();
        _getBorderRadiusFfi = lib
            .lookupFunction<_GetBorderRadiusNative, _GetBorderRadiusDart>(
              'handy_window_get_border_radius',
            );
      } on ArgumentError {
        _getBorderRadiusFfi = null;
      }
    }

    final fn = _getBorderRadiusFfi;
    if (fn == null) {
      return BorderRadius.zero;
    }

    final radii = fn(viewId);
    return _borderRadiusFromValues(
      topLeft: radii.topLeft,
      topRight: radii.topRight,
      bottomLeft: radii.bottomLeft,
      bottomRight: radii.bottomRight,
    );
  }

  static void addListener(int viewId, ValueChanged<BorderRadius> listener) {
    _ensureChannelInitialized();
    _listeners.putIfAbsent(viewId, () => {}).add(listener);
  }

  static void removeListener(int viewId, ValueChanged<BorderRadius> listener) {
    final listeners = _listeners[viewId];
    if (listeners == null) {
      return;
    }
    listeners.remove(listener);
    if (listeners.isEmpty) {
      _listeners.remove(viewId);
    }
  }

  static void _ensureChannelInitialized() {
    if (_channelInitialized) {
      return;
    }
    _channelInitialized = true;
    _channel.setMethodCallHandler(_handleMethodCall);
  }

  static Future<void> _handleMethodCall(MethodCall call) async {
    if (call.method != 'borderRadiusChanged') {
      return;
    }
    final args = call.arguments;
    if (args is! Map) {
      return;
    }
    final viewId = (args['viewId'] as num?)?.toInt();
    if (viewId == null) {
      return;
    }
    final listeners = _listeners[viewId];
    if (listeners == null || listeners.isEmpty) {
      return;
    }
    final borderRadius = _borderRadiusFromValues(
      topLeft: (args['topLeft'] as num?)?.toDouble() ?? 0.0,
      topRight: (args['topRight'] as num?)?.toDouble() ?? 0.0,
      bottomLeft: (args['bottomLeft'] as num?)?.toDouble() ?? 0.0,
      bottomRight: (args['bottomRight'] as num?)?.toDouble() ?? 0.0,
    );
    for (final listener in List<ValueChanged<BorderRadius>>.of(listeners)) {
      listener(borderRadius);
    }
  }

  static BorderRadius _borderRadiusFromValues({
    required double topLeft,
    required double topRight,
    required double bottomLeft,
    required double bottomRight,
  }) {
    if (topLeft <= 0 && topRight <= 0 && bottomLeft <= 0 && bottomRight <= 0) {
      return BorderRadius.zero;
    }
    return BorderRadius.only(
      topLeft: topLeft > 0 ? Radius.circular(topLeft) : Radius.zero,
      topRight: topRight > 0 ? Radius.circular(topRight) : Radius.zero,
      bottomLeft: bottomLeft > 0 ? Radius.circular(bottomLeft) : Radius.zero,
      bottomRight: bottomRight > 0 ? Radius.circular(bottomRight) : Radius.zero,
    );
  }
}

/// Clips [child] to match the native GTK/libhandy window corner radii on
/// Wayland where Flutter renders into a separate `wl_subsurface`.
///
/// The initial corner radii are read synchronously via FFI so the very first
/// frame renders with rounded corners without any startup flash. Subsequent
/// changes (such as maximize, unmaximize, fullscreen, tiling, or theme changes)
/// are delivered asynchronously over the `handy_window` method channel.
///
/// Uses [Clip.antiAlias] (zero offscreen `saveLayer` frame copies) and bypasses
/// clipping entirely when all corner radii are zero (e.g., on X11, when
/// maximized/fullscreen, or on non-Linux platforms).
class HandyWindow extends StatefulWidget {
  /// Creates a widget that clips [child] to the native window's rounded corners.
  const HandyWindow({super.key, required this.child});

  /// The widget below this widget in the tree.
  final Widget child;

  /// Convenience [TransitionBuilder] for `MaterialApp.builder` or
  /// `CupertinoApp.builder`.
  ///
  /// ```dart
  /// MaterialApp(
  ///   builder: HandyWindow.builder,
  ///   home: const MyHomePage(),
  /// )
  /// ```
  static Widget builder(BuildContext context, Widget? child) {
    return HandyWindow(child: child ?? const SizedBox.shrink());
  }

  @override
  State<HandyWindow> createState() => _HandyWindowState();
}

class _HandyWindowState extends State<HandyWindow> {
  int? _viewId;
  BorderRadius _borderRadius = BorderRadius.zero;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final viewId = View.of(context).viewId;
    if (_viewId != viewId) {
      if (_viewId != null) {
        _HandyWindowBinding.removeListener(_viewId!, _onBorderRadiusChanged);
      }
      _viewId = viewId;
      _borderRadius = _HandyWindowBinding.getBorderRadius(viewId);
      _HandyWindowBinding.addListener(viewId, _onBorderRadiusChanged);
    }
  }

  @override
  void dispose() {
    if (_viewId != null) {
      _HandyWindowBinding.removeListener(_viewId!, _onBorderRadiusChanged);
    }
    super.dispose();
  }

  void _onBorderRadiusChanged(BorderRadius borderRadius) {
    if (!mounted || _borderRadius == borderRadius) {
      return;
    }
    setState(() {
      _borderRadius = borderRadius;
    });
  }

  @override
  Widget build(BuildContext context) {
    if (_borderRadius == BorderRadius.zero) {
      return widget.child;
    }
    return ClipRRect(
      borderRadius: _borderRadius,
      clipBehavior: Clip.antiAlias,
      child: CustomPaint(
        foregroundPainter: _HandyWindowBorderPainter(_borderRadius),
        child: widget.child,
      ),
    );
  }
}

/// Paints the 1px inset highlight border matching GTK's `decoration-overlay`
/// (`inset 0 0 0 1px rgba(255, 255, 255, 0.07)` in `handy-window*.css`) on top
/// of Flutter content inside the rounded clip.
class _HandyWindowBorderPainter extends CustomPainter {
  const _HandyWindowBorderPainter(this.borderRadius);

  static const Color _highlightColor = Color.fromRGBO(255, 255, 255, 0.07);

  final BorderRadius borderRadius;

  @override
  void paint(Canvas canvas, Size size) {
    if (size.width < 1.0 || size.height < 1.0) {
      return;
    }

    const half = 0.5;
    final left = half;
    final right = size.width - half;
    final bottom = size.height - half;
    final bl = math.max(0.0, borderRadius.bottomLeft.x - half);
    final br = math.max(0.0, borderRadius.bottomRight.x - half);

    final paint = Paint()
      ..color = _highlightColor
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.0;

    if (borderRadius.topLeft.x > 0 || borderRadius.topRight.x > 0) {
      final rrect = RRect.fromLTRBAndCorners(
        left,
        half,
        right,
        bottom,
        topLeft: Radius.circular(math.max(0.0, borderRadius.topLeft.x - half)),
        topRight: Radius.circular(
          math.max(0.0, borderRadius.topRight.x - half),
        ),
        bottomLeft: Radius.circular(bl),
        bottomRight: Radius.circular(br),
      );
      canvas.drawRRect(rrect, paint);
      return;
    }

    // Native HdyHeaderBar is above FlView and already draws the top edge
    // highlight; continue the 1px stroke seamlessly along left, bottom, right.
    final path = Path()
      ..moveTo(left, 0)
      ..lineTo(left, bottom - bl);
    if (bl > 0) {
      path.arcToPoint(
        Offset(left + bl, bottom),
        radius: Radius.circular(bl),
        clockwise: false,
      );
    }
    path.lineTo(right - br, bottom);
    if (br > 0) {
      path.arcToPoint(
        Offset(right, bottom - br),
        radius: Radius.circular(br),
        clockwise: false,
      );
    }
    path.lineTo(right, 0);
    canvas.drawPath(path, paint);
  }

  @override
  bool shouldRepaint(_HandyWindowBorderPainter oldDelegate) {
    return oldDelegate.borderRadius != borderRadius;
  }
}
