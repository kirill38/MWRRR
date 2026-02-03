#include <errno.h>
#define PORTV4 4747
#define BUFSIZE 512

using namespace std;

extern mutex io_mtx_log;
extern mutex io_mtx_data;

// ---- UDP listener for V.4 format ----

int udplstn_v4(thread_conf* tc, queue<strplus>* &pbuf, atomic<bool>* ss){
	extern int s_v4;
	strplus stt;
	struct sockaddr_in si_me;
	struct sockaddr_in si_other;
	socklen_t slen;
	slen = sizeof(si_other);
	__u8 buf[ETH_FRAME_LEN];
	//__u8 buf[BUFSIZE];
	__u8* npack;
	int recv_len=-1;
	int error_count=0;
	int pl; //pack length
	bool stopsig = false;
	int recv_tryes = 4;

	//stt.tf = 1;
	
	const int len = strnlen(tc->iface_name.c_str(), IFNAMSIZ);
	if (len == IFNAMSIZ) {
	    {
		lock_guard<mutex> lock(io_mtx_log);
		printf("UDPMSU-reder V.1: Too long iface name\n");
	    }
	    return 0;
	}

	
    //while(!stopsig){
	
	if ((s_v4=socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP))==-1){
	    printf("socket() error. continue %d\n", error_count);
	    return 0;
	}
	
	tc->sck = &s_v4;
	
	setsockopt(s_v4, SOL_SOCKET, SO_BINDTODEVICE, tc->iface_name.c_str(), len);
		
	memset((char *) &si_me, 0, sizeof(struct sockaddr_in));
	si_me.sin_family = AF_INET;
	si_me.sin_port = htons(PORTV4);
	si_me.sin_addr.s_addr = htonl(INADDR_ANY);
	//si_me.sin_addr.s_addr = inet_addr("192.168.10.12");
	    printf("sizeof(si_me)=%d sizeof(struct sockaddr_in)=%d\n", sizeof(si_me), sizeof(struct sockaddr_in));
	    
	sleep(5);
	    
	if(bind(s_v4, (struct sockaddr*) &si_me, sizeof(si_me))==-1){
	    printf("bind() error. continue %d ERRNO = %s\n", error_count, strerror(errno));
            return 0;
        }
        
                
	while (!ss->load()){
		
		//while(recv_len<0 || recv_tryes){
		    recv_len = recvfrom(s_v4, buf, ETH_FRAME_LEN, 0, (struct sockaddr *) &si_other, &slen);
		    //recv_tryes--;
		//}
		
		if(si_other.sin_addr.s_addr>>24!=12){
		    printf("source address wrong! continue. %x", si_other.sin_addr.s_addr);
		    continue;
		}
		
		if (recv_len < 0){
		    	printf("recvfrom() error. continue %d recv_len=%d ERRNO = %s\n", error_count, recv_len, strerror(errno));    
			break;
		}
		
		if (recv_len < 25){
		    {
		        lock_guard<mutex> lock(io_mtx_log);
		        printf("msu UDP-reder V.3: Not the right package\n");
		    }
		    continue;  //goto begin of while cycle
		}

		stt.cl_ip = buf[0];

		for(int si = 1; si < recv_len; si=si+pl){
		    npackperpacket[(recv_len-1)/24]++;
		    npack = &buf[si];
		    pl = ((npack[3]) << 8 | npack[2])+24;
		
		    stt.nsec = ((((npack[14] >> 1) | ((npack[15] & 0x7) << 7)) * 1000) + ((npack[12] >> 7) | ( npack[13] << 1) | ((npack[14] & 0x1) << 9))) * 1000 + ((((npack[19]>>3)&0x1) | ((npack[12] & 0x7F) << 1)) * 5);
		    stt.sec =  ((( (npack[17]>>4) * 24 + ((npack[16] >> 7) | ((npack[17]&0xF) << 1))) * 60) + ((npack[16] & 0x7E) >> 1)) * 60 + ((npack[15] >> 3) | ((npack[16] & 0x1) << 5));
		    stt.hours = (npack[16] >> 7)|((npack[17]&0xF) << 1);
		    stt.days = (npack[17]>>4);
		    stt.chid = npack[0] & 0x7;
		    stt.cntr = npack[4] | (npack[5] << 8) | (npack[6] << 16) | (npack[7] << 24);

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
		    {
			//lock_guard<recursive_mutex> lock(io_mtx_r);
			lock_guard<mutex> lock(io_mtx_data);
			//stopsig = ss->load();
			//lock_guard<mutex> lock(io_mtx);
			pbuf->push(stt);
		    }
		}
		//lss = ss->load();
	}
	//lss = ss->load();
	close(s_v4); //close socket
    //}
	//if(error_count>=4)return 0;
	tc->end = true;
	return 1;
}