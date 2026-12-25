import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:handy_window/handy_window.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  const codec = StandardMethodCodec();

  Future<void> sendBorderRadiusChanged(
    WidgetTester tester, {
    required int viewId,
    double topLeft = 0,
    double topRight = 0,
    double bottomLeft = 0,
    double bottomRight = 0,
  }) async {
    final message = codec.encodeMethodCall(
      MethodCall('borderRadiusChanged', <String, Object>{
        'viewId': viewId,
        'topLeft': topLeft,
        'topRight': topRight,
        'bottomLeft': bottomLeft,
        'bottomRight': bottomRight,
      }),
    );
    await tester.binding.defaultBinaryMessenger.handlePlatformMessage(
      'handy_window',
      message,
      (_) {},
    );
    await tester.pump();
  }

  testWidgets('disables clipping and highlight when border radius is zero', (
    tester,
  ) async {
    await tester.pumpWidget(
      const HandyWindow(child: SizedBox(key: Key('content'))),
    );

    expect(find.byKey(const Key('content')), findsOneWidget);
    expect(
      tester.widget<ClipRRect>(find.byType(ClipRRect)).clipBehavior,
      Clip.none,
    );
    expect(
      tester.widget<CustomPaint>(find.byType(CustomPaint)).foregroundPainter,
      isNull,
    );
  });

  testWidgets('applies ClipRRect with Clip.antiAlias on native updates', (
    tester,
  ) async {
    await tester.pumpWidget(
      const HandyWindow(child: SizedBox(key: Key('content'))),
    );

    final viewId = tester.view.viewId;

    // Bottom corners rounded (header bar present).
    await sendBorderRadiusChanged(
      tester,
      viewId: viewId,
      bottomLeft: 12,
      bottomRight: 12,
    );

    final clipRRect = tester.widget<ClipRRect>(find.byType(ClipRRect));
    expect(clipRRect.clipBehavior, Clip.antiAlias);
    expect(
      clipRRect.borderRadius,
      const BorderRadius.only(
        bottomLeft: Radius.circular(12),
        bottomRight: Radius.circular(12),
      ),
    );
    expect(
      tester.widget<CustomPaint>(find.byType(CustomPaint)).foregroundPainter,
      isNotNull,
    );

    // All four corners rounded (no native header bar).
    await sendBorderRadiusChanged(
      tester,
      viewId: viewId,
      topLeft: 15,
      topRight: 15,
      bottomLeft: 15,
      bottomRight: 15,
    );
    expect(
      tester.widget<ClipRRect>(find.byType(ClipRRect)).borderRadius,
      const BorderRadius.all(Radius.circular(15)),
    );
    expect(
      tester.widget<CustomPaint>(find.byType(CustomPaint)).foregroundPainter,
      isNotNull,
    );

    // Ignores updates for a different viewId.
    await sendBorderRadiusChanged(
      tester,
      viewId: viewId + 1,
      topLeft: 20,
      topRight: 20,
      bottomLeft: 20,
      bottomRight: 20,
    );
    expect(
      tester.widget<ClipRRect>(find.byType(ClipRRect)).borderRadius,
      const BorderRadius.all(Radius.circular(15)),
    );

    // Maximized / unrounded -> disables clipping and foreground highlight.
    await sendBorderRadiusChanged(tester, viewId: viewId);
    expect(
      tester.widget<ClipRRect>(find.byType(ClipRRect)).clipBehavior,
      Clip.none,
    );
    expect(
      tester.widget<CustomPaint>(find.byType(CustomPaint)).foregroundPainter,
      isNull,
    );
    expect(find.byKey(const Key('content')), findsOneWidget);
  });

  testWidgets(
    'preserves child State across rounded and unrounded transitions',
    (tester) async {
      var initCount = 0;

      await tester.pumpWidget(
        HandyWindow(child: _StatefulChild(onInitState: () => initCount++)),
      );
      expect(initCount, 1);

      final viewId = tester.view.viewId;

      await sendBorderRadiusChanged(
        tester,
        viewId: viewId,
        bottomLeft: 15,
        bottomRight: 15,
      );
      await sendBorderRadiusChanged(tester, viewId: viewId); // maximized
      await sendBorderRadiusChanged(
        tester,
        viewId: viewId,
        bottomLeft: 15,
        bottomRight: 15,
      ); // unmaximized

      expect(initCount, 1);
    },
  );

  testWidgets('HandyWindow.builder wraps child in HandyWindow', (tester) async {
    await tester.pumpWidget(
      Builder(
        builder: (context) =>
            HandyWindow.builder(context, const SizedBox(key: Key('child'))),
      ),
    );

    expect(find.byType(HandyWindow), findsOneWidget);
    expect(find.byKey(const Key('child')), findsOneWidget);
  });
}

class _StatefulChild extends StatefulWidget {
  const _StatefulChild({required this.onInitState});

  final VoidCallback onInitState;

  @override
  State<_StatefulChild> createState() => _StatefulChildState();
}

class _StatefulChildState extends State<_StatefulChild> {
  @override
  void initState() {
    super.initState();
    widget.onInitState();
  }

  @override
  Widget build(BuildContext context) => const SizedBox();
}
