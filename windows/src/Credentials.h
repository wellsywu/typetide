#pragma once

#include <string>

namespace credentials {

std::string LoadCloudApiKey();
bool SaveCloudApiKey(const std::string& key);

/// 名词解释独立 API Key（单独的凭据条目，不与翻译 Key 混用）
std::string LoadExplainApiKey();
bool SaveExplainApiKey(const std::string& key);

} // namespace credentials
