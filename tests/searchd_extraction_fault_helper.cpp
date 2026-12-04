#include "searchd/extraction_protocol.h"

#include <QByteArray>
#include <QDataStream>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace HyprShelld::Searchd;

int main() {
  char mode = 0;
  if (::pread(3, &mode, 1, 0) != 1)
    return 1;
  switch (mode) {
  case 'T':
    for (;;)
      ::pause();
  case 'C':
    ::raise(SIGSEGV);
    return 1;
  case 'O': {
    const QByteArray bytes(64 * 1024, 'x');
    for (int i = 0; i < 200; ++i)
      if (::write(STDOUT_FILENO, bytes.data(), bytes.size()) < 0)
        return 1;
    return 0;
  }
  case 'M': {
    constexpr auto reservationBytes = maximumExtractionAddressSpaceBytes * 2;
    void *reservation = ::mmap(nullptr, reservationBytes, PROT_NONE,
                               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED)
      return errno == ENOMEM ? 77 : 1;
    ::munmap(reservation, reservationBytes);
    return 1;
  }
  case 'P': {
    rlimit memory{}, core{};
    if (::getrlimit(RLIMIT_AS, &memory) != 0 ||
        memory.rlim_max != maximumExtractionAddressSpaceBytes ||
        ::getrlimit(RLIMIT_CORE, &core) != 0 || core.rlim_max != 0 ||
        ::prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) != 1 ||
        ::socket(AF_INET, SOCK_STREAM, 0) != -1 || errno != EPERM ||
        ::fork() != -1 || errno != EPERM)
      return 1;
    for (int fd = 4; fd < 64; ++fd)
      if (::fcntl(fd, F_GETFD) != -1 || errno != EBADF)
        return 1;
    DocumentExtractionResult result;
    result.status = DocumentExtractionStatus::Complete;
    result.family = DocumentSourceFamily::TextAndMarkup;
    result.text = QStringLiteral("limits-enforced");
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << ExtractionProtocol::version;
    ExtractionProtocol::writeResult(stream, result);
    return ::write(STDOUT_FILENO, bytes.data(), bytes.size()) == bytes.size()
               ? 0
               : 1;
  }
  default: {
    constexpr char secret[] = "PRIVATE-WORKER-DIAGNOSTIC";
    static_cast<void>(::write(STDERR_FILENO, secret, sizeof(secret)));
    static_cast<void>(::write(STDOUT_FILENO, secret, sizeof(secret)));
    return 0;
  }
  }
}
