#include <stdio.h>
#include <sys/socket.h>
#include <net/if.h>
#include <linux/netlink.h>
#include <unistd.h>
#include <asm/types.h>
#include <linux/rtnetlink.h>
#include <string.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <arpa/inet.h>
#include <net/if_arp.h>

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

	struct ndmsg ndm;
	struct ifconf ifc;
	struct ifreq *ifr;
	char buffer[1024];
	int len;

	struct {
		struct nlmsghdr nlh;
		struct ndmsg ndm;
	} req;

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

	memset(&req, 0, sizeof(req));
	req.nlh.nlmsg_len = NLMSG_LENGTH(sizeof(struct ndmsg));
	req.nlh.nlmsg_type = RTM_GETNEIGH;
	req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
	req.nlh.nlmsg_seq = 1;
	req.nlh.nlmsg_pid = getpid();

	req.ndm.ndm_family = AF_INET;

	if (send(sock_fd, &req, req.nlh.nlmsg_len, 0) < 0) {
		perror("send");
		return 1;
	}

	int finished = 1;

	while (finished && (len = recv(sock_fd, buf, sizeof(buf), 0)) > 0) {
		struct nlmsghdr *nh = (struct nlmsghdr *)buf;

		for (; NLMSG_OK(nh, len); nh = NLMSG_NEXT(nh, len)) {

			if (nh->nlmsg_type == NLMSG_DONE) {
			 	finished = 0;
				break;
			}

			if (nh->nlmsg_type == NLMSG_ERROR) {
				perror("Netlink Error");
				return 1;
			}

			if (nh->nlmsg_type == RTM_NEWNEIGH) {
				struct ndmsg *ndm = (struct ndmsg *)NLMSG_DATA(nh);
				int attr_len = nh->nlmsg_len - NLMSG_LENGTH(sizeof(struct ndmsg));
				// we take ndm address, cast to char*, adding size of structure with alignment and casting back to struct rtattr *
				struct rtattr *rta = (struct rtattr *)((char *)ndm + NLMSG_ALIGN(sizeof(struct ndmsg)));
				struct rtattr *tb[NDA_MAX + 1];
				memset(tb, 0, sizeof(tb));

				while (RTA_OK(rta, attr_len)) {
					if (rta->rta_type <= NDA_MAX) {
						tb[rta->rta_type] = rta;
					}
					rta = RTA_NEXT(rta, attr_len);
				}

				if (tb[NDA_DST] && tb[NDA_LLADDR]) {
					char ip_str[INET_ADDRSTRLEN];
					unsigned char *mac;
					inet_ntop(AF_INET, RTA_DATA(tb[NDA_DST]), ip_str, sizeof(ip_str));
					mac = (unsigned char *)RTA_DATA(tb[NDA_LLADDR]);

					printf("Interface: %d | IP: %-15s | MAC: %02x:%02x:%02x:%02x:%02x:%02x\n", 
							ndm->ndm_ifindex, ip_str, 
							mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
				}
			}
		}
	}

	ifc.ifc_len = sizeof(buffer);
	ifc.ifc_buf = buffer;

	if (ioctl(sock_fd, SIOCGIFCONF, &ifc) == -1) {
		perror("ioctl error");
		close(sock_fd);
		return 1;
	}

	ifr = ifc.ifc_req;
	int num_interfaces = ifc.ifc_len / sizeof(struct ifreq);

	for (int i = 0; i < num_interfaces; i++) {
		struct ifreq *item = &ifr[i];
		//getting address
		struct sockaddr_in *addr = (struct sockaddr_in *)&item->ifr_addr;
		char *ip_str = inet_ntoa(addr->sin_addr);

		printf("%-10s %-20s \n", item->ifr_name, ip_str);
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