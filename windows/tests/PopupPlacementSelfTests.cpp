#include "SelfTests.h"
#include "PopupPlacement.h"
#include "TestSupport.h"

using selftest::Check;

void RunPopupPlacementSelfTests() {
    printf("[popup placement]\n");
    const RECT wa{0, 0, 1920, 1040};
    POINT kept = popupplacement::ClampToWorkArea(100, 200, 420, 300, wa, 8);
    Check(kept.x == 100 && kept.y == 200, "position inside work area is kept");
    POINT right = popupplacement::ClampToWorkArea(1800, 200, 420, 300, wa, 8);
    Check(right.x == 1920 - 420 - 8 && right.y == 200, "clamped to right edge");
    POINT bottom = popupplacement::ClampToWorkArea(100, 1000, 420, 300, wa, 8);
    Check(bottom.y == 1040 - 300 - 8, "clamped to bottom edge");
    POINT topLeft = popupplacement::ClampToWorkArea(-50, -50, 420, 300, wa, 8);
    Check(topLeft.x == 8 && topLeft.y == 8, "clamped to top-left");
    const RECT second{1920, 0, 3840, 1080};
    POINT other = popupplacement::ClampToWorkArea(2000, 100, 420, 300, second, 8);
    Check(other.x == 2000 && other.y == 100, "second monitor position is kept");
}
