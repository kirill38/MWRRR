extern mutex io_mtx_log;
extern mutex io_mtx_data;

#define PORT 4747

int sraw_v3;

int rawlstn_v3(thread_conf* tc,atomic<bool>* ss){
	unsigned int error_cnt=0;
	struct sockaddr_in si_other, si_me, s_in;
	struct sockaddr_ll s_ll;
	struct ifreq ifr;
	int fd;
	struct iphdr ip;
	struct tcphdr tcp;
	//struct ethhdr eth;
	struct ifparam {
	    in_addr ip;
	    __u32 mask;
	    int mtu;
	    int index;
	    short flags;
	} ifp1;
	ifparam *ifp;
	ifp = &ifp1;

	socklen_t slen;
	slen = sizeof(si_other);
	__u8 buf[ETH_FRAME_LEN];

	int recv_len=0;

	//get interface config
	memset((void *)&ifr, 0, sizeof(struct ifreq));
	if((fd = socket(AF_INET,SOCK_DGRAM,0))==-1){
	    printf("Socket AF_INET error.");
	    return 0;
	}
	sprintf(ifr.ifr_name,"%s",tc->iface_name.c_str());
	//get interface address
	if(ioctl(fd,SIOCGIFADDR,&ifr) < 0){
	    printf("ioctl get iface address error.");
	    //return 0;
	}
	memset((void *)&s_in, 0, sizeof(struct sockaddr_in));
	memcpy((void *)&s_in, (void *)&ifr.ifr_addr, sizeof(struct sockaddr));
	memcpy((void *)&ifp->ip, (void *)&s_in.sin_addr.s_addr, sizeof(__u32));
	//get mask
	if(ioctl(fd, SIOCGIFNETMASK, &ifr) < 0){
	    printf("ioctl get mask error.");
	    //return 0;
	}
	memset((void *)&s_in, 0, sizeof(struct sockaddr_in));
	memcpy((void *)&s_in, (void *)&ifr.ifr_netmask, sizeof(struct sockaddr));
	memcpy((void *)&ifp->mask, (void *)&s_in.sin_addr.s_addr, sizeof(u_long));
	//get MTU
	if(ioctl(fd, SIOCGIFMTU, &ifr) < 0){
	    printf("ioctl get MTU error.");
	    return 0;
	}
	ifp->mtu = ifr.ifr_mtu;
	//get interface index
	if(ioctl(fd, SIOCGIFINDEX, &ifr) < 0){
	    printf("ioctl iface index error.");
	    return 0;
	}
	ifp->index = ifr.ifr_ifindex;

	if (ioctl(fd, SIOCGIFFLAGS, &ifr) < 0) {
	    printf("ioctl iface flags error.");
	    return 0;
	}
	ifp->flags = ifr.ifr_flags;
	
	printf("IP: %s\n",inet_ntoa(ifp->ip));
	printf("Mask: %X\n",ifp->mask);
	printf("MTU: %d\n", ifp->mtu);
	printf("Interface index: %d\n", ifp->index);
	printf("Interface flags: %d\n", ifp->flags);

	close(fd);

	struct sock_filter bytecode[] = {
	    { 0x28, 0, 0, 0x0000000c },
	    { 0x15, 0, 14, 0x00000800 },
	    { 0x20, 0, 0, 0x0000001a },
	    { 0x54, 0, 0, 0xffff00ff },
	    { 0x15, 0, 11, 0xc0a80015 },
	    { 0x30, 0, 0, 0x00000017 },
	    { 0x15, 0, 9, 0x00000006 },
	    { 0x20, 0, 0, 0x0000001e },
	    { 0x54, 0, 0, 0xffff00ff },
	    { 0x15, 0, 6, 0xc0a8000a },
	    //{ 0x15, 0, 6, 0xc0a8000c },  when main @ unit 6
	    { 0x28, 0, 0, 0x00000014 },
	    { 0x45, 4, 0, 0x00001fff },
	    { 0xb1, 0, 0, 0x0000000e },
	    { 0x48, 0, 0, 0x0000000e },
	    { 0x15, 0, 1, 0x00000bbf },
	    { 0x6, 0, 0, 0x00040000 },
	    { 0x6, 0, 0, 0x00000000 },
	};
	struct sock_fprog code; 
	code.len = 17;
	code.filter = bytecode;

	if ((sraw_v3=socket(PF_PACKET, SOCK_RAW, htons(ETH_P_ALL)))<0){
	    printf("Socket PF_PACKET error.");
	    return (0); //if socket error
	}

	memset((void *)&s_ll, 0, sizeof(struct sockaddr_ll));

	s_ll.sll_family = PF_PACKET;
	s_ll.sll_protocol = htons(ETH_P_ALL);
	s_ll.sll_ifindex = ifp->index;

	if (bind(sraw_v3, (struct sockaddr*)&s_ll, sizeof(sockaddr_ll))<0){
	    close(sraw_v3);
	    printf("Bind error.");
            return (0); //if bind error
	}
	if (setsockopt(sraw_v3, SOL_SOCKET, SO_BINDTODEVICE, tc->iface_name.c_str(), strlen(tc->iface_name.c_str())+1) < 0){
	    printf("SetSockOpt error.");
	    close(sraw_v3);
	    return (0); //if socket error
	}

	if (setsockopt(sraw_v3, SOL_SOCKET, SO_ATTACH_FILTER, &code, sizeof(struct sock_fprog)) < 0){
	    printf("SetSockOpt error.");
	    close(sraw_v3);
	    return (0); //if socket error
	}

	//set mode
	//ifr.ifr_flags |= IFF_PROMISC;
	//if(ioctl(sraw18;_v2, SIOCSIFFLAGS, &ifr) < 0) {
	//    printf("ioctl set mode error.");
	//    close(sraw_v2);
	//    return (0);
	//}
	
	int sendsock;
	struct sockaddr_in serAddr;
          
        //create UDP a socket
	if ((sendsock = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
	    printf("socket creation error...\n");
	    return (0);
	}
	                        
	//server socket address
	memset((char *) &serAddr, 0, sizeof(struct sockaddr_in));
	serAddr.sin_family = AF_INET;
	serAddr.sin_port = htons(PORT);
	serAddr.sin_addr.s_addr = inet_addr("192.168.10.11");
	
	time_t t;

	while (!ss->load()){
		//memset(buf, 0, ETH_FRAME_LEN);
		recv_len = recvfrom(sraw_v3, (char *)buf, ifp->mtu + 18, 0, NULL, NULL);
		if (recv_len<0){
		    error_cnt++;
		    {
		        lock_guard<mutex> lock(io_mtx_log);
			printf("recvfrom() error. (recv_len = %d)\n", recv_len);
		    }
		    return (0);
		}

		if (recv_len < 78 && ((buf[54]|(buf[55]<<8))>>3)!=0x17B){
		    t = time(NULL);
		    {
		        lock_guard<mutex> lock(io_mtx_log);
	  	        printf("%s MSU 3 UDP forward reder V.2: Not the right package. CL_ID = %d\n", asctime(localtime(&t)), buf[28]);
		    }
		    continue;  //goto begin of while cycle
		}
		
		buf[53]=buf[28];
		//send_len = recv_len - 53;
		
		if(sendto(sendsock, &buf[53], recv_len-53, 0, (struct sockaddr*)&serAddr, sizeof(serAddr))<0){
		    error_cnt++;
		    {
		        lock_guard<mutex> lock(io_mtx_log);
			printf("sendto() error. (send_len = %d)\n", recv_len-53);
		    }
		    return (0);
		}
		
	}

	//ifr.ifr_flags &= ~(IFF_PROMISC);
	//if(ioctl(sraw_v2, SIOCSIFFLAGS, &ifr) < 0) {
	//    return 0;
	//    close(sraw_v2);
	//}
	
	close(sraw_v3); //close socket
	close(sendsock);
	return (1);
}
