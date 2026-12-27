#include "browser.h"
#include "include/cef_ssl_info.h"
#include "pulse.h"

namespace blood {
namespace {
auto Bytes(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
}  // namespace

Text Resolve(const Text& input, int engine, bool shortcuts) {
  const auto first = input.find_first_not_of(L" \t\n\r");
  const bool literal = !shortcuts && first != Text::npos && input[first] == L'!';
  const auto utf8 = CefString(literal ? L"?" + input : input).ToString();
  std::array<uint8_t, 3 * 8192 + 128> out;
  auto count = bb_resolve(Bytes(utf8), utf8.size(), engine, out.data(), out.size());
  if (blood_last_trap_code() || count == 0 || count > out.size()) return {};
  CefString result;
  result.FromString(std::string(reinterpret_cast<const char*>(out.data()), count));
  return WebUrl(result.ToWString()) ? result.ToWString() : Text{};
}

bool WebUrl(const Text& url) {
  if (url.empty() || url.size() > 32768 || url.find_first_of(L"\r\n\t\\") != Text::npos ||
      url.find(L'\0') != Text::npos)
    return false;
  CefURLParts parts;
  if (!CefParseURL(url, parts)) return false;
  const auto scheme = CefString(&parts.scheme);
  return (scheme == "https" || scheme == "http") && parts.host.length && !parts.username.length &&
         !parts.password.length;
}

Text Origin(const Text& url) {
  CefURLParts parts;
  if (!WebUrl(url) || !CefParseURL(url, parts)) return {};
  return CefString(&parts.origin).ToWString();
}

bool Secure(const Web& web) {
  if (!web || !web->IsValid()) return false;
  auto entry = web->GetHost()->GetVisibleNavigationEntry();
  if (!entry || !entry->IsValid()) return false;
  auto status = entry->GetSSLStatus();
  return status && status->IsSecureConnection() && !CefIsCertStatusError(status->GetCertStatus()) &&
         status->GetContentStatus() == SSL_CONTENT_NORMAL_CONTENT;
}

Text Host(const Text& url) {
  CefURLParts parts;
  if (!CefParseURL(url, parts)) return {};
  auto host = CefString(&parts.host).ToWString();
  return host.starts_with(L"www.") ? host.substr(4) : host;
}

Text ReadEdit(HWND edit) {
  Text text(GetWindowTextLengthW(edit) + 1, L'\0');
  text.resize(GetWindowTextW(edit, text.data(), static_cast<int>(text.size())));
  return text;
}

Text DisplayName(const SessionTab& page) {
  if (page.url.empty()) return L"New tab";
  return page.title.empty() ? Host(page.url) : page.title;
}

std::vector<Row>* MatchBucket(RankedRows& buckets, const std::string& q, const std::string& label,
                              const std::string& url) {
  const int rank = bb_rank(Bytes(q), q.size(), Bytes(label), label.size(), Bytes(url), url.size());
  if (blood_last_trap_code() || rank < 1 || rank > static_cast<int>(buckets.size())) return nullptr;
  return &buckets[rank - 1];
}
}  // namespace blood
