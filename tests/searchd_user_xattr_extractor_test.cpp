#include "searchd/user_xattr_extractor.h"
#include "searchd/extraction_process.h"
#include <QCoreApplication>

#include <QByteArray>

#include <fcntl.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <utility>
#include <vector>

using namespace HyprShelld::Searchd;

namespace {

#define REQUIRE(condition)                                                     \
  do {                                                                         \
    if (!(condition))                                                          \
      throw std::runtime_error(#condition);                                    \
  } while (false)

class UniqueFd final {
public:
  explicit UniqueFd(const int descriptor = -1) : descriptor_(descriptor) {}
  ~UniqueFd() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }
  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;
  [[nodiscard]] int get() const { return descriptor_; }

private:
  int descriptor_;
};

[[nodiscard]] UniqueFd anonymousFile() {
  std::array<char, 64> path{};
  constexpr char pattern[] = "/tmp/hyprshelld-xattr-test-XXXXXX";
  std::copy_n(pattern, sizeof(pattern), path.begin());
  const auto descriptor = ::mkstemp(path.data());
  REQUIRE(descriptor >= 0);
  REQUIRE(::unlink(path.data()) == 0);
  REQUIRE(::write(descriptor, "payload", 7) == 7);
  REQUIRE(::fsync(descriptor) == 0);
  return UniqueFd(descriptor);
}

void setAttribute(const int descriptor, const char *name,
                  const QByteArray &value) {
  REQUIRE(::fsetxattr(descriptor, name, value.constData(), value.size(), 0) ==
          0);
}

void setAttribute(const int descriptor, const QByteArray &name,
                  const QByteArray &value) {
  setAttribute(descriptor, name.constData(), value);
}

void defaultOffAndEmptyAreSafe() {
  const auto file = anonymousFile();
  auto result =
      extractUserExtendedAttributesIsolated(file.get(), false);
  REQUIRE(result.status == UserExtendedAttributeExtractionStatus::Disabled);
  REQUIRE(result.text.isEmpty());
  result = extractUserExtendedAttributesIsolated(file.get(), true);
  REQUIRE(result.status == UserExtendedAttributeExtractionStatus::Complete);
  REQUIRE(result.text.isEmpty());
}

void extractsOnlyBoundedTextualUserNamespace() {
  const auto file = anonymousFile();
  setAttribute(file.get(), "user.zeta", QByteArrayLiteral("second value"));
  setAttribute(file.get(), "user.alpha", QByteArrayLiteral("first\nvalue"));
  setAttribute(file.get(), "user.invalid", QByteArray("bad\0value", 9));
  setAttribute(file.get(), QByteArrayLiteral("user.bad\nname"),
               QByteArrayLiteral("must not cross"));
  setAttribute(file.get(), "user.too-large",
               QByteArray(maximumUserExtendedAttributeValueBytes + 1, 'x'));

  const auto result =
      extractUserExtendedAttributesIsolated(file.get(), true);
  REQUIRE(result.status ==
          UserExtendedAttributeExtractionStatus::CompleteWithSkips);
  REQUIRE(result.text.startsWith(QStringLiteral("user.alpha: first value\n")));
  REQUIRE(result.text.contains(QStringLiteral("user.zeta: second value\n")));
  REQUIRE(!result.text.contains(QStringLiteral("user.invalid")));
  REQUIRE(!result.text.contains(QStringLiteral("must not cross")));
  REQUIRE(!result.text.contains(QStringLiteral("user.too-large")));
  REQUIRE(result.invalidTextValues == 2);
  REQUIRE(result.resourceLimitedValues == 1);
  REQUIRE(result.text.size() <= maximumUserExtendedAttributeTextCodeUnits);
}

void cancellationAndDeadlineFailClosed() {
  const auto file = anonymousFile();
  setAttribute(file.get(), "user.private", QByteArrayLiteral("secret value"));
  const auto expired = ExtractionDeadline(ExtractionDeadline::Clock::now());
  auto result = extractUserExtendedAttributesIsolated(
      file.get(), true, {}, expired);
  REQUIRE(result.status ==
          UserExtendedAttributeExtractionStatus::TimeBudgetExceeded);
  REQUIRE(result.error ==
          UserExtendedAttributeExtractionError::TimeBudgetExceeded);
  REQUIRE(result.text.isEmpty());

  std::stop_source stop;
  stop.request_stop();
  result = extractUserExtendedAttributesIsolated(file.get(), true,
                                                           stop.get_token());
  REQUIRE(result.status == UserExtendedAttributeExtractionStatus::Cancelled);
  REQUIRE(result.text.isEmpty());
}

void rejectsInvalidDescriptorWithoutPathFallback() {
  const auto result = extractUserExtendedAttributesFromFileDescriptor(-1, true);
  REQUIRE(result.status == UserExtendedAttributeExtractionStatus::Failed);
  REQUIRE(result.error ==
          UserExtendedAttributeExtractionError::DescriptorDuplicationFailed);
  REQUIRE(result.text.isEmpty());
}

} // namespace

int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  const std::vector<std::pair<const char *, std::function<void()>>> tests{
      {"default-off-and-empty-safe", defaultOffAndEmptyAreSafe},
      {"bounded-textual-user-namespace",
       extractsOnlyBoundedTextualUserNamespace},
      {"cancellation-deadline-fail-closed", cancellationAndDeadlineFailClosed},
      {"invalid-descriptor-no-path-fallback",
       rejectsInvalidDescriptorWithoutPathFallback},
  };
  for (const auto &[name, test] : tests) {
    try {
      test();
      std::cout << "PASS " << name << '\n';
    } catch (const std::exception &error) {
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
      return 1;
    }
  }
  return 0;
}
