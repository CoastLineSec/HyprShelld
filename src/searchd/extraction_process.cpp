#include "extraction_process.h"
#include "extraction_protocol.h"

#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <mutex>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld::Searchd {
namespace {
using namespace ExtractionProtocol;

std::mutex executableMutex;
QString executablePath = QStringLiteral(HYPRSHELLD_EXTRACT_EXECUTABLE_PATH);
enum class Failure { None, Helper, Resource, Timeout, Cancelled };

// The worker needs neither networking nor descendants. Filesystem access is
// still the same-user boundary; this is resource/fault isolation, not a claim
// that native libraries execute in a filesystem sandbox.
bool restrictWorker() {
#if defined(__x86_64__)
  constexpr auto architecture = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
  constexpr auto architecture = AUDIT_ARCH_AARCH64;
#else
#error "Extractor syscall isolation requires a supported Linux architecture"
#endif
  const sock_filter filter[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, architecture, 1, 0),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
#if defined(__x86_64__)
      BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, 0x40000000, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
#endif
#define DENY_SYSCALL(name)                                                     \
  BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_##name, 0, 1),                       \
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM)
      DENY_SYSCALL(socket),
      DENY_SYSCALL(socketpair),
      DENY_SYSCALL(connect),
      DENY_SYSCALL(clone),
      DENY_SYSCALL(clone3),
#ifdef SYS_fork
      DENY_SYSCALL(fork),
      DENY_SYSCALL(vfork),
#endif
#undef DENY_SYSCALL
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
  };
  const sock_fprog program{static_cast<unsigned short>(std::size(filter)),
                           const_cast<sock_filter *>(filter)};
  const rlimit memory{maximumExtractionAddressSpaceBytes,
                      maximumExtractionAddressSpaceBytes};
  const rlimit cpu{2, 2};
  const rlimit core{0, 0};
  const rlimit files{64, 64};
  return ::setrlimit(RLIMIT_AS, &memory) == 0 &&
         ::setrlimit(RLIMIT_CPU, &cpu) == 0 &&
         ::setrlimit(RLIMIT_CORE, &core) == 0 &&
         ::setrlimit(RLIMIT_NOFILE, &files) == 0 &&
         ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 &&
         ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0;
}

Failure run(const int descriptor, const QByteArray &request,
            QByteArray &response, const std::stop_token cancellation,
            const ExtractionDeadline &deadline, QString helper) {
  const auto hardDeadline =
      ExtractionDeadline::after(filesystemExtractionTimeBudget);
  if (cancellation.stop_requested())
    return Failure::Cancelled;
  if (deadline.expired())
    return Failure::Timeout;
  if (request.size() > maximumRequestBytes)
    return Failure::Helper;
  if (helper.isEmpty()) {
    std::lock_guard lock(executableMutex);
    helper = executablePath;
  }
  if (!QFileInfo(helper).isAbsolute())
    return Failure::Helper;
  // Keep fd 3 free of QProcess's own pipe setup, then duplicate only in the
  // child. CloseFileDescriptors runs after this modifier and retains fd 3.
  const auto source = ::fcntl(descriptor, F_DUPFD_CLOEXEC, 4);
  if (source < 0)
    return Failure::Helper;
  QProcess worker;
  worker.setProgram(helper);
  worker.setArguments({});
  worker.setWorkingDirectory(QStringLiteral("/"));
  QProcessEnvironment environment;
  environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
  worker.setProcessEnvironment(environment);
  worker.setStandardErrorFile(QProcess::nullDevice());
  worker.setUnixProcessParameters(
      {QProcess::UnixProcessFlag::CloseFileDescriptors, 4});
  const auto parentPid = ::getpid();
  worker.setChildProcessModifier([source, parentPid, &worker] {
    if (::dup2(source, inputDescriptor) != inputDescriptor ||
        ::fcntl(inputDescriptor, F_SETFD, 0) != 0 ||
        ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid ||
        !restrictWorker())
      worker.failChildProcessModifier("extractor isolation");
  });
  worker.start();
  // start() forks before returning; the child has its own reference now.
  ::close(source);
  worker.write(request);
  worker.closeWriteChannel();
  Failure failure = Failure::None;
  for (;;) {
    if (cancellation.stop_requested()) {
      failure = Failure::Cancelled;
      break;
    }
    if (deadline.expired() || hardDeadline.expired()) {
      failure = Failure::Timeout;
      break;
    }
    const auto remaining = maximumExtractionResponseBytes - response.size();
    response += worker.read(remaining + 1);
    if (response.size() > maximumExtractionResponseBytes) {
      failure = Failure::Resource;
      break;
    }
    if (worker.state() == QProcess::NotRunning) {
      if (worker.exitStatus() != QProcess::NormalExit || worker.exitCode() != 0)
        failure = worker.exitCode() == 77 || worker.exitCode() == SIGXCPU
                      ? Failure::Resource
                      : Failure::Helper;
      break;
    }
    static_cast<void>(worker.waitForReadyRead(10));
  }
  if (worker.state() != QProcess::NotRunning) {
    worker.kill();
    static_cast<void>(worker.waitForFinished(1000));
  }
  if (failure != Failure::None)
    response.clear();
  return failure;
}

template <typename Result>
Result extract(const int descriptor, const QByteArray &request,
               const std::stop_token cancellation,
               const ExtractionDeadline &deadline, const QString &helper) {
  QByteArray response;
  auto failure =
      run(descriptor, request, response, cancellation, deadline, helper);
  Result result;
  if (failure == Failure::None) {
    QDataStream stream(response);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 responseVersion = 0;
    stream >> responseVersion;
    readResult(stream, result);
    if (responseVersion == version && stream.status() == QDataStream::Ok &&
        stream.atEnd())
      return result;
    failure = Failure::Helper;
  }
  // Never retain partial content, metadata, or raw worker diagnostics.
  result = {};
  using Status = decltype(result.status);
  using Error = decltype(result.error);
  result.status = failure == Failure::Timeout     ? Status::TimeBudgetExceeded
                  : failure == Failure::Cancelled ? Status::Cancelled
                                                  : Status::Failed;
  result.error = failure == Failure::Timeout     ? Error::TimeBudgetExceeded
                 : failure == Failure::Cancelled ? Error::Cancelled
                 : failure == Failure::Resource  ? Error::ResourceLimitExceeded
                                                 : Error::HelperFailed;
  return result;
}

void writeRequest(QDataStream &stream, Kind kind, QStringView basename,
                  quint64 size) {
  stream.setVersion(QDataStream::Qt_6_0);
  stream << version << quint8(kind);
  writeText(stream, basename.toString());
  stream << size;
}
} // namespace

void setExtractionHelperExecutable(QString executable) {
  std::lock_guard lock(executableMutex);
  executablePath = std::move(executable);
}

DocumentExtractionResult extractDocumentIsolated(
    int descriptor, QStringView basename, quint64 size,
    const DocumentExtractionPolicy &policy, std::stop_token cancellation,
    const ExtractionDeadline &deadline, const QString &helperExecutable) {
  QByteArray request;
  QDataStream stream(&request, QIODevice::WriteOnly);
  writeRequest(stream, Kind::Document, basename, size);
  stream << policy.includeTextAndMarkupContents
         << policy.includeSourceCodeContents << policy.includeDocumentContents
         << policy.includeDocumentMetadata << quint8(policy.maximumInputSize);
  return extract<DocumentExtractionResult>(descriptor, request, cancellation,
                                           deadline, helperExecutable);
}

MediaMetadataExtractionResult extractMediaMetadataIsolated(
    int descriptor, QStringView basename, quint64 size,
    const MediaMetadataExtractionPolicy &policy, std::stop_token cancellation,
    const ExtractionDeadline &deadline, const QString &helperExecutable) {
  QByteArray request;
  QDataStream stream(&request, QIODevice::WriteOnly);
  writeRequest(stream, Kind::Media, basename, size);
  stream << policy.includeDescriptiveMetadata << policy.includeEmbeddedLocation
         << quint8(policy.maximumInputSize);
  return extract<MediaMetadataExtractionResult>(
      descriptor, request, cancellation, deadline, helperExecutable);
}

UserExtendedAttributeExtractionResult extractUserExtendedAttributesIsolated(
    int descriptor, bool enabled, std::stop_token cancellation,
    const ExtractionDeadline &deadline, const QString &helperExecutable) {
  QByteArray request;
  QDataStream stream(&request, QIODevice::WriteOnly);
  writeRequest(stream, Kind::ExtendedAttributes, {}, 0);
  stream << enabled;
  return extract<UserExtendedAttributeExtractionResult>(
      descriptor, request, cancellation, deadline, helperExecutable);
}
} // namespace HyprShelld::Searchd
