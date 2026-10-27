import XCTest
@testable import TypeTide

/// 弹窗尺寸与关闭方式设置（与 Windows tests/PopupPlacementSelfTests.cpp 的规则一致）
@MainActor
final class PopupSizeTests: XCTestCase {
    private let keys = [AppSettings.Keys.popupDismiss, AppSettings.Keys.popupMaxWidth,
                        AppSettings.Keys.popupMaxHeight, AppSettings.Keys.popupWidth,
                        AppSettings.Keys.popupHeight]
    private var saved: [String: Any] = [:]

    override func setUp() {
        super.setUp()
        for key in keys {
            if let value = UserDefaults.standard.object(forKey: key) { saved[key] = value }
            UserDefaults.standard.removeObject(forKey: key)
        }
    }

    override func tearDown() {
        for key in keys {
            if let value = saved[key] { UserDefaults.standard.set(value, forKey: key) }
            else { UserDefaults.standard.removeObject(forKey: key) }
        }
        saved = [:]
        super.tearDown()
    }

    func testClampHonoursMaximumMinimumAndVisibleArea() {
        let visible = CGRect(x: 0, y: 0, width: 1920, height: 1040)
        XCTAssertEqual(PopupSizeLimits.clamp(CGSize(width: 600, height: 400), maxWidth: 520, maxHeight: 440,
                                             visible: visible, margin: 8),
                       CGSize(width: 520, height: 400))
        XCTAssertEqual(PopupSizeLimits.clamp(CGSize(width: 100, height: 50), maxWidth: 520, maxHeight: 440,
                                             visible: visible, margin: 8),
                       CGSize(width: 360, height: 200))
        XCTAssertEqual(PopupSizeLimits.clamp(CGSize(width: 1100, height: 900), maxWidth: 1200, maxHeight: 1200,
                                             visible: CGRect(x: 0, y: 0, width: 1000, height: 700), margin: 8),
                       CGSize(width: 984, height: 684))
    }

    func testDefaultsAndSanitizing() {
        XCTAssertEqual(AppSettings.popupDismiss, .clickOutside)
        XCTAssertEqual(AppSettings.popupMaxWidth, 520)
        XCTAssertEqual(AppSettings.popupMaxHeight, 440)
        XCTAssertNil(AppSettings.popupManualSize)

        UserDefaults.standard.set(5000.0, forKey: AppSettings.Keys.popupMaxWidth)
        UserDefaults.standard.set(10.0, forKey: AppSettings.Keys.popupMaxHeight)
        XCTAssertEqual(AppSettings.popupMaxWidth, 520, "out-of-range maximum falls back to default")
        XCTAssertEqual(AppSettings.popupMaxHeight, 440)

        UserDefaults.standard.set(100.0, forKey: AppSettings.Keys.popupWidth)
        XCTAssertNil(AppSettings.popupManualSize, "half a remembered size means automatic")
        UserDefaults.standard.set(150.0, forKey: AppSettings.Keys.popupHeight)
        XCTAssertEqual(AppSettings.popupManualSize, CGSize(width: 360, height: 200), "raised to the minimum")
    }

    func testRoundTripAndReset() {
        AppSettings.popupDismiss = .manual
        AppSettings.popupMaxWidth = 800
        AppSettings.popupManualSize = CGSize(width: 640, height: 380)
        XCTAssertEqual(AppSettings.popupDismiss, .manual)
        XCTAssertEqual(AppSettings.popupMaxWidth, 800)
        XCTAssertEqual(AppSettings.popupManualSize, CGSize(width: 640, height: 380))
        XCTAssertTrue(PopupController.currentLayout().fillsWindow)

        AppSettings.popupManualSize = nil
        XCTAssertNil(AppSettings.popupManualSize)
        let layout = PopupController.currentLayout()
        XCTAssertFalse(layout.fillsWindow)
        XCTAssertEqual(layout.width, 400, "default popup width stays below the maximum")
    }

    func testSettingsFieldClamp() {
        XCTAssertEqual(BehaviorSettingsView.clampLimit(0, minimum: 360, fallback: 520), 520)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(100, minimum: 360, fallback: 520), 360)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(5000, minimum: 360, fallback: 520), 1200)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(700, minimum: 360, fallback: 520), 700)
    }
}
