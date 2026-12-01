//
//  SelfTests.h — windows/tests 中的自检入口，由 src/SelfTest.cpp 的 RunSelfTests 调用。
//
#pragma once

void RunPopupPlacementSelfTests();
void RunExplainSelfTests();
void RunWebSearchSelfTests();  // 由 RunExplainSelfTests 调用
void RunHandoffSelfTests();    // 由 RunExplainSelfTests 调用
void RunLocalizationSelfTests();
void RunSettingsLocalizationSelfTests();
void RunThemedButtonSelfTests();
void RunLoggerSelfTests();
void RunElevationSelfTests();
void RunReadTextSelfTests();
