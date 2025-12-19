#include <stdio.h>
#include <sys/socket.h>
#include <net/if.h>
#include <linux/netlink.h>
#include <unistd.h>
#include <asm/types.h>
#include <linux/rtnetlink.h>
#include <string.h>


int main()
{
	int sock_fd;
	struct sockaddr_nl sa;
	struct nlmsghdr buf[8192/sizeof(struct nlmsghdr)];
	struct iovec iov = { buf, sizeof(buf) };
	struct nlmsghdr *nh;	/* The nlmsghdr with payload to send */
	struct msghdr msg;
	int sequence_number = 0;
	int size;

	nh = (struct nlmsghdr *)buf;

	memset(&sa, 0, sizeof(sa));
	sa.nl_family = AF_NETLINK;
	sa.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE;

	sock_fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
	if (sock_fd < 0) {
		perror("socket");
		return 1;
	}

	if (bind(sock_fd, (struct sockaddr *) &sa, sizeof(sa)) < 0) {
		perror("bind");
		return 1;
	}

	struct sockaddr_nl dest_addr;
	memset(&dest_addr, 0, sizeof(dest_addr));
	dest_addr.nl_family = AF_NETLINK;
	dest_addr.nl_pid = 0;
	dest_addr.nl_groups = 0;

	memset(&sa, 0, sizeof(sa));
	nh->nlmsg_len = NLMSG_LENGTH(0); // payload length without header
	nh->nlmsg_pid = 0; // for kernel PID = 0, for your own process getpid()
	nh->nlmsg_seq = ++sequence_number;
	nh->nlmsg_type = NLMSG_NOOP;
	/* Request an ack from kernel by setting NLM_F_ACK */
	nh->nlmsg_flags |= NLM_F_ACK | NLM_F_REQUEST;

	// set iov for the real size of data we are sending
	iov.iov_base = buf;
	iov.iov_len = nh->nlmsg_len;

	while (1) {
		msg = (struct msghdr) { 
			.msg_name = &dest_addr,
			.msg_namelen = sizeof(dest_addr), 
			.msg_iov = &iov, 
			.msg_iovlen = 1 
		};

		if (sendmsg(sock_fd, &msg, 0) < 0) {
			perror("sendmsg");
		} else {
			printf("Message sent.\n");
		}

		// now we are ready to have full size of buf
		iov.iov_base = buf;
		iov.iov_len = sizeof(buf);

		msg = (struct msghdr) { &sa, sizeof(sa), &iov, 1, NULL, 0, 0 };
		size = recvmsg(sock_fd, &msg, 0);

		if (size < 0) {
			perror("recvmsg");
			return 1;
		}

		for (nh = (struct nlmsghdr *) buf; NLMSG_OK (nh, size);
			nh = NLMSG_NEXT (nh, size)) {

			printf("Received msg type: %d\n", nh->nlmsg_type);
			/* The end of multipart message */
			if (nh->nlmsg_type == NLMSG_DONE) break;

			if (nh->nlmsg_type == NLMSG_ERROR) continue;

			if (nh->nlmsg_type == RTM_NEWLINK || nh->nlmsg_type == RTM_DELLINK) {
				struct ifinfomsg *ifi = (struct ifinfomsg *) NLMSG_DATA(nh);
				printf("[LINK EVENT] Interface Index: %d, Type: %s\n", 
						ifi->ifi_index,
						(nh->nlmsg_type == RTM_NEWLINK) ? "NEWLINK (Up/Change)" : "DELLINK (Removed)");
					
				if (ifi->ifi_flags & IFF_RUNNING) {
					printf("  -> State: CABLE CONNECTED (Running)\n");
				} else {
					printf("  -> State: DISCONNECTED\n");
				}
			}
			// changing ip addr
			else if (nh->nlmsg_type == RTM_NEWADDR || nh->nlmsg_type == RTM_DELADDR) {
				struct ifaddrmsg *ifa = (struct ifaddrmsg *) NLMSG_DATA(nh);
				printf("[ADDR EVENT] Interface Index: %d, Type: %s\n", 
						ifa->ifa_index,
						(nh->nlmsg_type == RTM_NEWADDR) ? "NEWADDR (Added)" : "DELADDR (Removed)");
			}
			// changing route
			else if (nh->nlmsg_type == RTM_NEWROUTE || nh->nlmsg_type == RTM_DELROUTE) {
				printf("[ROUTE EVENT] Route table changed\n");
			}
		}
	}

	return 0;
}