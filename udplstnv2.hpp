#include <arpa/inet.h>
#include <linux/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <linux/ip.h>
#include <linux/tcp.h>
#include <linux/filter.h>

#define BUFLEN 65536
#define PORTV2 4242
#define PORTV3 4343
#define BUFSIZE 512

int s_v2;
int s_v3;
int sraw_v1;
int sraw_v2;
extern mutex io_mtx_data;
extern mutex io_mtx_log;

unsigned int timediff[256];

unsigned int npackperpacket[] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

// ---- UDP listener for V.2 format ----

int udplstn_v2(queue<strplus>* &pbuf, atomic<bool>* ss){
	strplus stt;
	struct sockaddr_in si_me;
	struct sockaddr_in si_other;
	socklen_t slen;
	slen = sizeof(si_other);
	unsigned char buf[BUFLEN];
	__u8 buff[ETH_FRAME_LEN];
	int recv_len;
	unsigned int flags;
	unsigned int utclo;
	unsigned int utchi;
	unsigned int nsec;
	unsigned int ctr;
	unsigned int chid;
	int uport = PORTV2;
	//stt.tf = 0;

	if ((s_v2=socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))==-1)
		return 0;
	
	memset((char *) &si_me, 0, sizeof(si_me));
	si_me.sin_family = AF_INET;
	si_me.sin_port = htons(uport);
	si_me.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(s_v2, (struct sockaddr*) &si_me, sizeof(si_me))==-1)
                return 0;


	while (!ss->load()){
		recv_len = recvfrom(s_v2, buf, BUFLEN, 0, (struct sockaddr *) &si_other, &slen);
		if (recv_len ==-1)
			return 0;
		if (recv_len < 12){
		    {
		        lock_guard<mutex> lock(io_mtx_log);
		        printf("U-reder V.2: Not the right package\n");
		    }
		    continue;  //goto begin of while cycle
		}

		flags = (unsigned int) buf[3];
		stt.pol = flags&1;
		utclo = (buf[4] << 24) | (buf[5] << 16) | (buf[6] << 8) | buf[7];
		stt.sec = utclo;

		ctr = (buf[8] << 24) | (buf[9] << 16) | (buf[10] << 8) | buf[11];

		if (recv_len > 16){
		    nsec = (buf[12] << 24) | (buf[13] << 16) | (buf[14] << 8) | buf[15];
		    stt.nsec = nsec;
		}else{
		    nsec = 0;
		}
		if (recv_len > 20)
		    utchi = (buf[16] << 24) + (buf[17] << 16) + (buf[18] << 8) + buf[19];

		chid = (utchi & 0x000000C0) >> 6;
		stt.chid = chid;

		utchi = utchi & 0x0000003F;

		stt.cl_ip = si_other.sin_addr.s_addr >> 24;

		{
		    lock_guard<mutex> lock(io_mtx_data);
		    pbuf->push(stt);
		}
	}

	close(s_v2); //close socket
	return 1;
}

// ---- UDP listener fov V.3 format ----

int udplstn_v3(queue<strplus>* &pbuf, atomic<bool>* ss){
	strplus stt;
	struct sockaddr_in si_me;
	struct sockaddr_in si_other;
	socklen_t slen;
	slen = sizeof(si_other);
	unsigned char buf[BUFLEN];
	int recv_len=0;
	unsigned int flags;
	unsigned int utclo;
	unsigned int utchi;
	unsigned int nsec;
	unsigned int ctr;
	int last_ctr=0;
	int uport = PORTV3;
	//stt.tf = 0;

	if ((s_v3=socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))==-1)
	    return 0; //if socket error

	memset((char *) &si_me, 0, sizeof(si_me));
	si_me.sin_family = AF_INET;
	si_me.sin_port = htons(uport);
	si_me.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(s_v3, (struct sockaddr*) &si_me, sizeof(si_me))==-1)
            return 0; //if bind error

	while (!ss->load()){
		recv_len = recvfrom(s_v3, buf, BUFLEN, 0, (struct sockaddr *) &si_other, &slen);
		if (recv_len ==-1)
		    return 0;
		if (recv_len < 12){
		    {
		        lock_guard<mutex> lock(io_mtx_log);
	  	        printf("U-reder V.3: Not the right package\n");
		    }
		    continue;  //goto begin of while cycle
		}

		flags = (unsigned int) buf[0];
		stt.pol = flags >> 7;
		ctr = (buf[1] << 8) + buf[2];
		utclo = (buf[4] << 24) + (buf[5] << 16) + (buf[6] << 8) + buf[7];
		nsec = (buf[8] << 24) + (buf[9] << 16) + (buf[10] << 8) + buf[11];
		stt.sec = utclo;
		stt.nsec = nsec;

		stt.cl_ip = si_other.sin_addr.s_addr >> 24;

		stt.chid = flags & 0x3;

		{
		    lock_guard<mutex> lock(io_mtx_data);
		    pbuf->push(stt);
		}
	}

	close(s_v3); //close socket
	//tc->end = true;
	return 1;
}

int rawlstn_v1(struct thread_conf* tc, queue<strplus>* &pbuf, atomic<bool>* ss){
	strplus stt;
	//char conv_buf[65536];
	//char hex_conv_buf[4];
	//string s_line;
	struct sockaddr_in si_me;
	struct sockaddr_in si_other;
	socklen_t slen;
	slen = sizeof(si_other);
	unsigned char buf[65536];
	__u16 ctr;
	__u32 last_ctr[256][4] = {0};
	int recv_len;
	unsigned int inport;
	
	//stt.tf = 0;

	const int len = strnlen(tc->iface_name.c_str(), IFNAMSIZ);
	if (len == IFNAMSIZ) {
	    {
		lock_guard<mutex> lock(io_mtx_log);
		printf("R-reder V.1: Too long iface name\n");
	    }
	    return 0;
	}

	if ((sraw_v1=socket(AF_INET, SOCK_RAW, IPPROTO_UDP))==-1)
	    return 0; //if socket error

	setsockopt(sraw_v1, SOL_SOCKET, SO_BINDTODEVICE, tc->iface_name.c_str(), len);

	while (!ss->load()){
		recv_len = recvfrom(sraw_v1, buf, BUFLEN, 0, (struct sockaddr *) &si_other, &slen);
		if (recv_len ==-1)
		    return 0;
		if (recv_len < 48){
		    {
		        lock_guard<mutex> lock(io_mtx_log);
	  	        printf("R-reder V.1: Not the right package\n");
		    }
		    continue;  //goto begin of while cycle
		}
		inport = (buf[20] << 8) | buf[21];
		stt.sec = (buf[32] << 24) | (buf[33] << 16) | (buf[34] << 8) | buf[35];

		if(inport==4343){
		    stt.nsec = (buf[36] << 24) | (buf[37] << 16) | (buf[38] << 8) | buf[39];
		    stt.pol = buf[28] >> 7;
		    stt.chid = buf[28] & 0x3;
		    ctr = (buf[29] << 8) | buf[30];
		}
		if(inport==42){
		    stt.nsec = (buf[40] << 24) | (buf[41] << 16) | (buf[42] << 8) | buf[43];
		    stt.pol = buf[31]&1;
		    stt.chid = (buf[47] & 0x000000C0) >> 6;
		    ctr = (buf[36] << 24) | (buf[37] << 16) | (buf[38] << 8) | buf[39];
		    //ctr = (buf[38] << 8) | buf[39];
		}
		
		stt.cl_ip = si_other.sin_addr.s_addr >> 24;

		if(ctr>(last_ctr[stt.cl_ip][stt.chid]&0x0000FFFF))stt.cntr = last_ctr[stt.cl_ip][stt.chid]&0xFFFF0000 | ctr;
		else stt.cntr = (last_ctr[stt.cl_ip][stt.chid]+0x10000)&0xFFFF0000 | ctr;
		
		last_ctr[stt.cl_ip][stt.chid] = stt.cntr;
		
		//stt.cntr = ctr;


		{
		    lock_guard<mutex> lock(io_mtx_data);
		    pbuf->push(stt);
		}
	}

	close(sraw_v1); //close socket
	tc->end = true;
	return 1;
}


int rawlstn_v2(struct thread_conf* tc, queue<strplus>* &pbuf, atomic<bool>* ss){
	strplus stt;
	char conv_buf[1024];
	char hex_conv_buf[4];
	string s_line;
	int ii;
	unsigned int error_cnt=0;
	int pl; //pack length
	int flags;
	int utclo;
	__u8* npack;
	bool stopsig = false;
	
	struct sockaddr_in si_other, si_me, s_in;
	struct sockaddr_ll s_ll;
	struct ifreq ifr;
	int fd;
	struct iphdr ip;
	struct tcphdr tcp;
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
	unsigned int sec;
	unsigned int nsec,usec,msec;
	//unsigned int ctr;
	
	//stt.tf = 1;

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
	    return 0;
	}
	memset((void *)&s_in, 0, sizeof(struct sockaddr_in));
	memcpy((void *)&s_in, (void *)&ifr.ifr_addr, sizeof(struct sockaddr));
	memcpy((void *)&ifp->ip, (void *)&s_in.sin_addr.s_addr, sizeof(__u32));
	//get mask
	if(ioctl(fd, SIOCGIFNETMASK, &ifr) < 0){
	    printf("ioctl get mask error.");
	    return 0;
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
	    printf("ioctl iface index error.");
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

	if ((sraw_v2=socket(PF_PACKET, SOCK_RAW, htons(ETH_P_ALL)))<0){
	    printf("Socket PF_PACKET error.");
	    return 0; //if socket error
	}
	tc->sck = &sraw_v2;

	memset((void *)&s_ll, 0, sizeof(struct sockaddr_ll));

	s_ll.sll_family = PF_PACKET;
	s_ll.sll_protocol = htons(ETH_P_ALL);
	s_ll.sll_ifindex = ifp->index;

	if (bind(sraw_v2, (struct sockaddr*)&s_ll, sizeof(sockaddr_ll))<0){
	    close(sraw_v2);
	    printf("Bind error.");
            return 0; //if bind error
	}
	if (setsockopt(sraw_v2, SOL_SOCKET, SO_BINDTODEVICE, tc->iface_name.c_str(), strlen(tc->iface_name.c_str())+1) < 0){
	    printf("SetSockOpt error.");
	    close(sraw_v2);
	    return 0; //if socket error
	}

	if (setsockopt(sraw_v2, SOL_SOCKET, SO_ATTACH_FILTER, &code, sizeof(struct sock_fprog)) < 0){
	    printf("SetSockOpt error.");
	    close(sraw_v2);
	    return 0; //if socket error
	}

	//set mode
	//ifr.ifr_flags |= IFF_PROMISC;
	//if(ioctl(sraw_v2, SIOCSIFFLAGS, &ifr) < 0) {
	//    printf("ioctl set mode error.");
	//    close(sraw_v2);
	//    return (0);
	//}

	int pcnt = 100;

	while (!stopsig){
		//pcnt--;

		//bzero(buf, BUFLEN);
		memset(buf, 0, ETH_FRAME_LEN);
		recv_len = recvfrom(sraw_v2, (char *)buf, ifp->mtu + 18, 0, NULL, NULL);
		if (recv_len<0){
		    error_cnt++;
		    //printf("error count = %d",error_cnt);
		    //ifr.ifr_flags &= ~(IFF_PROMISC);
		    //if(ioctl(fd, SIOCSIFFLAGS, &ifr) < 0) {
			//printf("set modeoff error.");
			//close(fd);
		    //}
		    printf("recvfrom() error. (recv_len = %d)\n", recv_len);
		    //if(error_cnt>=100){
			//printf("error count = %d",error_cnt);
			//return 0;
		    //}
		    
	    	    //continue;
		    return 0;
		}
		memcpy((void *)&ip, buf + ETH_HLEN, sizeof(struct iphdr));
		//if(((ip.version)!=4)||((ip.saddr >> 24)!=21)||((ip.daddr >> 24)!=10))continue;
		//memcpy((void *)&eth, buf, ETH_HLEN);
		memcpy((void *)&tcp, buf + ETH_HLEN + ip.ihl * 4, sizeof(struct tcphdr));

		
		//if(((ip.version)!=4)||((ip.saddr >> 24)!=201))continue;
		//{
		//    lock_guard<mutex> lock(io_mtx);
		//    printf("%X (%d)\t->\t",ip.saddr, ntohs(tcp.source));
		//    printf("%X (%d)\t[%d]\n",ip.daddr, ntohs(tcp.dest), recv_len);
		//}
		
		stt.cl_ip = (ip.saddr >> 16) & 0xFF;

		if (recv_len < 78){
		    {
		        lock_guard<mutex> lock(io_mtx_log);
	  	        printf("R-reder V.2: Not the right package\n");
		    }
		    continue;  //goto begin of while cycle
		}
		
		for(int si = 54; si < recv_len; si=si+pl){
		    //cout << si << endl;
		    npackperpacket[(recv_len-54)/24]++;
		    npack = &buf[si];
		    pl = ((npack[3]) << 8 | npack[2])+24;
		    //pl = 24;
		    //cout << ((npack[0]|(npack[1]<<8))>>3) << " --- " << endl;
		    if(((npack[0]|(npack[1]<<8))>>3)!=0x17B){
			cout << "not 17b" << endl;
			continue;
		    }
		
		

		    //sec = ((npack[15] >> 3) | ((npack[16] & 0x1) << 5));
		    //msec = (npack[14] >> 1) | ((npack[15] & 0x7) << 7);
		    stt.nsec =	((((npack[14] >> 1) | ((npack[15] & 0x7) << 7)) * 1000) + ((npack[12] >> 7) | ( npack[13] << 1) | ((npack[14] & 0x1) << 9))) * 1000 + ((((npack[19]>>3)&0x1) | ((npack[12] & 0x7F) << 1)) * 5);
		    //   (ms*1000 + us)*1000 + ns

		    //usec = ((npack[12] >> 7) | ( npack[13] << 1) | ((npack[14] & 0x1) << 9));
		    stt.sec =       ((( (npack[17]>>4) * 24 + ((npack[16] >> 7) | ((npack[17]&0xF) << 1))) * 60) + ((npack[16] & 0x7E) >> 1)) * 60 + ((npack[15] >> 3) | ((npack[16] & 0x1) << 5));
		    stt.hours = (npack[16] >> 7)|((npack[17]&0xF) << 1);
		    stt.days = (npack[17]>>4);
		    //   (h*60 + m)*60 + s
		    //nsec = ((((npack[19]>>3)&0x1) | ((npack[12] & 0x7F) << 1)) * 5);

		    //stt.pol = 0x1;
		    stt.chid = npack[0] & 0x7;
		    
		    stt.cntr = npack[4] | (npack[5] << 8) | (npack[6] << 16) | (npack[7] << 24);
		    
		    //stt.sec = sec;
		    //stt.nsec = nsec;

		    //cout << stt.sec << "." << stt.nsec << " pl: " << pl << endl;

		    //bzero(conv_buf, 1024);
		    //sprintf(conv_buf,"V3.0.1#IP:%d.%d.%d.%d:%4d#Timestamp:%d.%09d#Ctr:%d#Pol:%d#ChannelID:%d#Raw:",ip.saddr&0xFF, (ip.saddr>>8)&0xFF,(ip.saddr>>16)&0xFF,(ip.saddr>>24)&0xFF, ntohs(si_other.sin_port),sec,nsec,ctr,stt.pol,stt.chid);
		    //sprintf(conv_buf,"V3.0.1#IP:%s:%4d#Timestamp:%d.%09d#Ctr:%d#Pol:%d#ChannelID:%d#Raw:",inet_ntoa(si_other.sin_addr), ntohs(si_other.sin_port),utclo,nsec,ctr,(flags >> 7),flags & 0x3);
		    //s_line = string(conv_buf);
		    //cout << s_line << endl;
		    //bzero(hex_conv_buf, 4);
		    //for (ii=0; ii < 24; ii++){
			//sprintf(hex_conv_buf,"%02X ", npack[ii]);
			//s_line.append(hex_conv_buf);
		    //}

		    //s_line.push_back('\n');
		    //stt.str = s_line;
		    //{
			//lock_guard<mutex> lock(io_mtx);
			//cout << s_line;
		    //}
		    //if(stt.chid!=1)continue;
		    {
			lock_guard<mutex> lock(io_mtx_data);
			stopsig = ss->load();
			pbuf->push(stt);
		    }
		}
	}

	//ifr.ifr_flags &= ~(IFF_PROMISC);
	//if(ioctl(sraw_v2, SIOCSIFFLAGS, &ifr) < 0) {
	//    return 0;
	//    close(sraw_v2);
	//}
	close(sraw_v2); //close socket
	int ending = 0;
	while(recvfrom(sraw_v2, (char *)buf, ifp->mtu + 18, 0, NULL, NULL)>=0)ending++;
	cout << ending << endl;
	//close(fd);
	tc->end = true;
	return 1;
}