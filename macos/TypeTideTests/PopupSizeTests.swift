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
        XCTAssertEqual(AppSettings.popupMaxWidth, 520, "unset width uses the default")
        XCTAssertEqual(AppSettings.popupMaxHeight, 440)

        UserDefaults.standard.set(0.0, forKey: AppSettings.Keys.popupMaxWidth)
        UserDefaults.standard.set(-5.0, forKey: AppSettings.Keys.popupMaxHeight)
        XCTAssertNil(AppSettings.popupMaxWidth, "0 means automatic width")
        XCTAssertNil(AppSettings.popupMaxHeight, "non-positive means no height limit")

        UserDefaults.standard.set(100.0, forKey: AppSettings.Keys.popupMaxWidth)
        UserDefaults.standard.set(5000.0, forKey: AppSettings.Keys.popupMaxHeight)
        XCTAssertEqual(AppSettings.popupMaxWidth, 360, "raised to the minimum")
        XCTAssertEqual(AppSettings.popupMaxHeight, 5000, "large values are allowed")
    }

    func testLegacyDraggedSizeMigrates() {
        UserDefaults.standard.set(640.0, forKey: AppSettings.Keys.popupWidth)
        UserDefaults.standard.set(380.0, forKey: AppSettings.Keys.popupHeight)
        AppSettings.migrateLegacyPopupSize()
        XCTAssertEqual(AppSettings.popupMaxWidth, 640)
        XCTAssertEqual(AppSettings.popupMaxHeight, 380)
        XCTAssertNil(UserDefaults.standard.object(forKey: AppSettings.Keys.popupWidth))
        XCTAssertNil(UserDefaults.standard.object(forKey: AppSettings.Keys.popupHeight))
    }

    func testLayoutFollowsSizeSetting() {
        AppSettings.popupDismiss = .manual
        AppSettings.popupMaxWidth = 700
        AppSettings.popupMaxHeight = 450
        XCTAssertEqual(AppSettings.popupDismiss, .manual)
        var layout = PopupController.currentLayout()
        XCTAssertFalse(layout.fillsWindow)
        XCTAssertEqual(layout.width, 700, "set width is used as the popup width")
        XCTAssertEqual(layout.bodyMaxHeight, 300, "height limit minus the chrome")

        AppSettings.popupMaxWidth = nil
        AppSettings.popupMaxHeight = nil
        layout = PopupController.currentLayout()
        XCTAssertEqual(layout.width, TypeTideTheme.Control.popupWidth, "empty width uses the default width")
        XCTAssertGreaterThan(layout.bodyMaxHeight, 300, "empty height is limited only by the screen")
    }

    func testSettingsFieldClamp() {
        XCTAssertEqual(BehaviorSettingsView.clampLimit(nil, minimum: 360), 0, "empty field means automatic")
        XCTAssertEqual(BehaviorSettingsView.clampLimit(0, minimum: 360), 0)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(100, minimum: 360), 360)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(5000, minimum: 360), 5000)
        XCTAssertEqual(BehaviorSettingsView.clampLimit(99999, minimum: 360), 9999)
    }
}
