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

  testWidgets('bypasses ClipRRect when border radius is zero', (tester) async {
    await tester.pumpWidget(
      const HandyWindow(
        child: SizedBox(key: Key('content')),
      ),
    );

    expect(find.byKey(const Key('content')), findsOneWidget);
    expect(find.byType(ClipRRect), findsNothing);
  });

  testWidgets('applies ClipRRect with Clip.antiAlias on native updates', (
    tester,
  ) async {
    await tester.pumpWidget(
      const HandyWindow(
        child: SizedBox(key: Key('content')),
      ),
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
      const BorderRadius.only(
        bottomLeft: Radius.circular(12),
        bottomRight: Radius.circular(12),
      ),
    );

    // Maximized / unrounded -> removes ClipRRect completely.
    await sendBorderRadiusChanged(tester, viewId: viewId);
    expect(find.byType(ClipRRect), findsNothing);
    expect(find.byKey(const Key('content')), findsOneWidget);
  });

  testWidgets('HandyWindow.builder wraps child in HandyWindow', (tester) async {
    await tester.pumpWidget(
      Builder(
        builder: (context) => HandyWindow.builder(
          context,
          const SizedBox(key: Key('child')),
        ),
      ),
    );

    expect(find.byType(HandyWindow), findsOneWidget);
    expect(find.byKey(const Key('child')), findsOneWidget);
  });
}
