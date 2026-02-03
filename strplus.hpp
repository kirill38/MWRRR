#include <string.h>
//#include <arpa/inet.h>
//#include <net/if.h>
//#include <netinet/in.h>
//#include <netdb.h>
//#include <netinet/if_ether.h>
//#include <linux/socket.h>
//#include <sys/ioctl.h>
//#include <net/if.h>
//#include <linux/in.h>
#include <linux/types.h>
//#include <stdio.h>
//#include <signal.h>
//#include <sys/socket.h>
//#include <linux/if_ether.h>
//#include <linux/if_packet.h>
//#include <linux/in.h>
//#include <linux/ip.h>
//#include <linux/tcp.h>
//#include <linux/filter.h>

using namespace std;

struct strplus{
    //string str;
    //int tf; //time format (WR = 0, MSU = 1)
    unsigned int sec,nsec;
    unsigned int cl_count;
    __u8 cl_ip;
    unsigned int pol=1;
    unsigned int chid;
    __u32 cntr;
    unsigned long long diff;
    unsigned long long diff2;
    bool unique = true;
    __u16 hours=0;
    __u16 days=0;
    __u16 mark=0;
    unsigned int bn=0;
};