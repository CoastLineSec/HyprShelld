#include <linux/nl80211.h>
#include <net/if.h>
#include <netlink/attr.h>
#include <netlink/genl/ctrl.h>
#include <netlink/genl/genl.h>
#include <netlink/msg.h>
#include <unistd.h>

/* iwd can start an access point but does not expose the driver's station
 * isolation switch. The kernel checks the caller's CAP_NET_ADMIN. */
int main(int argc, char** argv)
{
    if (argc != 2 || geteuid() != 0)
        return 1;
    unsigned int index = if_nametoindex(argv[1]);
    struct nl_sock* socket = nl_socket_alloc();
    struct nl_msg* message = nlmsg_alloc();
    int result = 1;
    if (!index || !socket || !message || genl_connect(socket) != 0)
        goto done;
    int family = genl_ctrl_resolve(socket, "nl80211");
    if (family <= 0
        || !genlmsg_put(message, NL_AUTO_PORT, NL_AUTO_SEQ, family, 0, NLM_F_ACK, NL80211_CMD_SET_BSS, 0))
        goto done;
    if (nla_put_u32(message, NL80211_ATTR_IFINDEX, index) != 0
        || nla_put_u8(message, NL80211_ATTR_AP_ISOLATE, 1) != 0)
        goto done;
    if (nl_send_auto(socket, message) >= 0 && nl_wait_for_ack(socket) == 0)
        result = 0;
done:
    if (message)
        nlmsg_free(message);
    if (socket)
        nl_socket_free(socket);
    return result;
}
