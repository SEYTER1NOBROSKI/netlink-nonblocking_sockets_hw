#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>

int main()
{
	int sock_fd;
	struct sockaddr_in address;
	int addrlen = sizeof(address);
	struct ifconf ifc;
	struct ifreq *ifr;
	char buffer[1024];

	if ((sock_fd = socket(AF_INET, SOCK_DGRAM, 0)) == 0) {
		perror("socket failed");
		exit(EXIT_FAILURE);
	}

	if (fcntl(sock_fd, F_SETFL, O_NONBLOCK) < 0) {
		perror("fcntl failed");
		close(sock_fd);
		exit(EXIT_FAILURE);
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

	close(sock_fd);
	return 0;
}