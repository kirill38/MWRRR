#include <iostream>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include <list>
#include <unistd.h>
#include <queue>
#include <cstdlib>
#include <iomanip>
#include <atomic>
#include <signal.h>
#include <time.h>
#include <locale.h>
#include <fcntl.h> 
#include <chrono>
#include <cmath>

#include "./strplus.hpp"
#include "./ptconfig.hpp"
#include "./udplstnv2.hpp"
#include "./udpfwd.hpp"
#include "./udpmsulstn.hpp"
#include "./readwrfile.hpp"

using namespace std;

// Split former io_mtx into two independent mutexes:
//  - io_mtx_log  : protects console output
//  - io_mtx_data : protects shared queue pointer swaps / pushes
mutex io_mtx_log;
mutex io_mtx_data;


#define MAXFILES 2
#define FILESIZE 2
#define PAUSE 50000
#define CHID 0
#define CHMASK 0b1

#define NoC 15 //number of clusters +1

//int uports[] = { 4242, 4343, 0 };
//string ifaces[] = {"","",""};


const char* colo[NoC] = {"\0","\0","\0","\e[38;5;6m\0","\e[38;5;5m\0","\e[38;5;4m\0","\e[38;5;3m\0","\e[38;5;2m\0","\e[38;5;1m\0","\e[38;5;1m\0"};
//const char* sycolo[2] = {"\e[48;5;18;38;5;27mw\e[0m","\e[48;5;58;38;5;3mm\e[0m"};
const char* sycolo[2] = {"\e[38;5;27mw\e[0m","\e[38;5;3mm\e[0m"};
char ck[] = {1,6,36};
__u8 rgbscalar(unsigned int n,unsigned int max_n){

    __u8 rgb[]={0,0,0};

    if(n>=max_n) return (16 + (36*5) + (6*5) + 5);

    //if(max_n==0) return (16 + (36*rgb[2]) + (6*rgb[1]) + rgb[0]);
    max_n++;

    int R = 18*n/max_n;

    rgb[R/6]=5-R%6;

    if(R/6<2)rgb[R/6+1]=R%6;
    else rgb[0]=R%6;
    return (16 + (36*rgb[2]) + (6*rgb[1]) + rgb[0]);

}

//unsigned int msu_nd[] = {0,1,1,1,1,1,1,1,1}; //normal counter differences
//unsigned int wr_nd[] = {0,2,4,2,2,2,2,2,4}; //normal counter differences
const unsigned int nd[2][NoC] = {{0,2,2,2,2,2,2,2,4,2,2,2,2,2,2},
		 	         {0,1,1,1,1,1,1,1,1,1,1,1,1,1,1}};
		 	         


struct sumandcount {
    int sum;
    int cnt;
};

sumandcount sc[NoC][NoC];

int wr_init_cluster;
int wr_second_cluster_shift;
int insys_deltha;
float insys_coin_deltha;

//unsigned int doubled[9];
char str_buf[256];
__u32 last_cnt[2][NoC][4]; //  [device][cluster][channel]


unsigned long long dL[NoC] = {0,0,0,0,0,0,0,0,201,0,0,0,0,0,0}; //lower limit for double pulse delay
unsigned long long dU[NoC] = {0,0,0,0,0,0,0,0,250,0,0,0,0,0,0}; //upper limit for dounble pulse delay  218->250
unsigned long long dmin[NoC] = {0,0,0,0,0,0,0,0,300,0,0,0,0,0,0};
unsigned long long dmax[NoC] = {0,0,0,0,0,0,0,0,  0,0,0,0,0,0,0};
unsigned long long temp_diff;
unsigned int maxevtd[2][NoC] = {1};
unsigned int maxevtd_fl[2][NoC] = {1};

unsigned long long last_t[2][NoC][4]; //[wr|msu][cluster][channel]
unsigned long long last_T[2][NoC][4]; //same but in other cycle
unsigned long long last_c[2][NoC][4]; //same but in other cycle
//unsigned int nda[] = {2,1,1,1};
unsigned int nnd_stat[2][NoC][32];
unsigned int nun_stat[2][NoC];
unsigned int mlt_stat[2][NoC];
long long diff_nsec_stat[NoC];

unsigned int co_stat[2][NoC]; //coinsidence status line
long long insysdelay[NoC] = {0}; //intersystem delays
long long insysdelayns[NoC] = {0};
long long bn_array[2][33] = {0};

unsigned long long evtd[2][NoC][32] = {0}; //[wr|msu][cluster][time difference bin]
unsigned int evtd_fl[2][NoC][32] = {0}; //[wr|msu][cluster][time difference bin flowong]
unsigned int evtd_fl_count = 0;

unsigned int no_mark_stat_cum[2][NoC] = {0};
unsigned int min_isd_ind=1;
__u64 currentmarked[2][NoC] = {0};
__u64 prevmarked[2][NoC] = {0};
//long long **exchangemarked;

void error(const char *msg){
    perror(msg);
    exit(1);
}
//                                            1                        2                      3                        4                                     5                     6                       7                                8                         9                     10                      11                 12         13     14
int cabshi[2][NoC] = { {0,   60+617+80+20+50+10+0  ,    0+267+100+25+30+20+240  ,    0+367+0+10+140+0+210  ,    0+300+120+50+20+20+190  ,   60+300+100+30+40+20+170  ,    0+83+80+0+60+10+240  ,    0+83+120+40+20+10+210  ,    0+83+140+55+20+0+230  ,   0+567+160+30+0+220  ,    0+0+120+30+10+10+225  ,    0+650+170  ,    0+650+220  ,    0+1175  ,   0+300  },
		       {0, 7151+617+80+20+50+10+0+3, 4336+267+100+25+30+20+240+1, 2857+367+0+10+140+0+210+0, 4288+300+120+50+20+20+190+2, 3698+300+100+30+40+20+170+0, 5094+83+80+0+60+10+240+2, 5900+83+120+40+20+10+210+3, 1116+83+140+55+20+0+230+1, 100+567+160+30+0+220-1, 2181+0+120+30+10+10+225+0, 1276+650+170-2,    0+650+220-2, 1436+1175+1,3503+300-2}};
//                                              |                          |
//                                     29-11-2025                 29-11-2025
//
//
//


// 60 - means old SPEC firmware (v.2.1)
//int calshi[NoC] =      {0,    0,  700,  500,  633,  633, 1067, 1067, 1067, 100, 1233};

unsigned int window2d[NoC][NoC] = { {    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000},
				    {    0,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000,10000}};

vector<unsigned int> v_diffs[2][NoC];


//list<strplus> vv[2];
vector<strplus> vv[2];

void print_vec(const std::vector<strplus>& vec)
{
    for (auto x: vec) {
         printf("%d.%08d ", x.sec, x.nsec);
    }
    std::cout << '\n';
}

int NT = 0;

unsigned int vsize = 12;

//thread_conf** ptc;
thread_conf* ptconf;
vector<thread_conf*> ptc;

void gettimefilename(char *str) {
	time_t theTime = time(NULL);
	struct tm *aTime = localtime(&theTime);
	sprintf(str,"%04d%02d%02d%02d%02d%02d.XXXXXX",aTime->tm_year+1900,aTime->tm_mon+1,aTime->tm_mday,aTime->tm_hour,aTime->tm_min,aTime->tm_sec);
}

bool m_stop_signal = false; //main stop signal
bool stop_by_system = false;
//atomic<unsigned int> wd_count(1); //watch dog counter

void mode_off()
{
    //if(getifconf(iface.c_str(), &ifp, PROMISC_MODE_OFF) < 0) {
	//cout << "Mode_off on  intarfce " << iface << " error." << endl;
	//exit(-1);
    //}
    return;
}

int s_v4;

void sigint_handler(int signal){
    cout << "Signal " << signal << " received...Quitting." << endl;
    unsigned int check_count;

    for(int i=0;i<NT;i++){
        ptc[i]->t_stop_signal.store(true);
        check_count = 10;
        while(check_count && !ptc[i]->end){
	    usleep(1000);
	    check_count--;
        }
        if(!check_count){
    	    cout << "Thread " << i << " is not stopped by signal! Performing shutdown interface..." << endl;
    	    shutdown(*ptc[i]->sck, SHUT_RDWR);
    	}else{
    	     cout << "Thread " << i << " stopped @ count " << check_count << " (x 100ms)." << endl;
	}
    }

    vsize = 0;
    m_stop_signal = true;
    cout << "Shutdown threads done." << endl;
}

unsigned int iv_ar[2][NoC][33];
unsigned int ws_stat[2][NoC] = {0}; //wrong incoming sequence statistics
unsigned int iv,av,max_av = 0;
unsigned int swar1[2][32] = {0};
unsigned int swar2[2][32] = {0};
unsigned int swar3[2][32] = {0};
unsigned int clap_stat[2][NoC][NoC] = {0};
unsigned int min_diff_stat[2][NoC] = {0};
unsigned int wrong_diff_stat[2][NoC] = {0};
unsigned int pair_diff_stat[2][NoC][NoC][601] = {0};
unsigned int pair_diff_max = 2;
__u64 mean_pair_diff[2][NoC][NoC] = {0};
const unsigned int range = 180;
unsigned int sq_sum[2*2*range];
//int shind [NoC+NoC] = {0};
std::ofstream ofs3("stat3.file", std::ofstream::app);
std::ofstream ofs4("stat4.file", std::ofstream::app);

void PrintStats(){
    //unsigned int swar1[2][32]={0};
    unsigned int temp_val;
    unsigned int temp_sw;
    for(int k=0; k<2; k++){
	for(int i=0;i<NoC;i++){
	    for(int j=0;j<32;j++){
		temp_val = iv_ar[k][i][j];
		temp_sw=0;
		while(temp_val){
		    temp_val=temp_val/10;
		    temp_sw++;
		}
		if(swar1[k][j]<temp_sw)swar1[k][j]=temp_sw;
		//cout << k << "." << i << "."  << j << "."  << swar1[k][j] << " ";
	    }
	    //cout << endl;
	}
	//cout << endl;
    }
    std::ofstream ofs("stat.file", std::ofstream::trunc);
    //cout << "---- dive depth statistics ----" << endl;
    ofs << "---- dive depth statistics ----";
    for(int k=0; k<2; k++){
	ofs  << endl;
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		//cout << (unsigned int)iv_ar[k][i][j] << " ";
		ofs << setw(swar1[k][j]) << (unsigned int)iv_ar[k][i][j] << " ";
	    }
	    //cout << "(max_av = " << iv_ar[k][i][32] << ")" << endl;
	    ofs << setw(0) << "(max_av = " << iv_ar[k][i][32] << ")" << endl;
	}
	//cout << endl;
	//ofs << endl;
    }
	//cout << "(max_av = " << max_av << ")"<< endl;

    ofs << "---- not unique records statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    ofs << nun_stat[k][i] << " ";
	}
	ofs << endl;
    }
    ofs << "---- trigger multiplicity statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
	    ofs << mlt_stat[k][i] << " ";
	}
	ofs << endl;
    }

    ofs << "---- MSU npacks statistics ----" << endl;

    for(int i=0;i<16;i++){
	ofs << npackperpacket[i] << " ";
    }
    ofs << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		temp_val = nnd_stat[k][i][j];
		temp_sw=0;
		while(temp_val){
		    temp_val=temp_val/10;
		    temp_sw++;
		}
		if(swar2[k][j]<temp_sw)swar2[k][j]=temp_sw;
	    }
	}
    }
    
    ofs << "---- cntr diffs statistics ----";
    //for(int k=0;k<2;k++){
	ofs  << endl;
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		ofs << setw(swar2[0][j]) << nnd_stat[0][i][j] << " ";
	    }
	    
	    ofs << "  =  ";
	    
	    for(int j=0;j<32;j++){
		ofs << setw(swar2[1][j]) << nnd_stat[1][i][j] << " ";
	    }
	    
	    ofs << endl;
	}
	//ofs << endl;
    //}
    
    //---- print buffers dump ----
    //ofs << "-- buffers dump --" << endl;
    //for(int i=0;i<=NT;i++){
	//ofs << "(" << ptc[i]->p_fifo2->size() << ")b" << i << ": " << endl; 
    //wqa}
    ofs << "-- size of vv --" << endl;
    for(int i=0;i<2;i++){
	ofs << "Size of vv[" << i << "] = " << vv[i].size() << endl;
    }
    ofs << "---- cluster takes part in double coincidiences ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    ofs << setw(6) << co_stat[k][i];
	}
	ofs << setw(0) << endl;
    }
    ofs << "---- inter-system delays (ms) ----" << endl;
    for(int i=1;i<NoC;i++){
	ofs << setw(6) << insysdelay[i]/1000000;
    }
    ofs << endl <<  "---- inter-system delays differnces (ns) ----" <<  endl;
    for(int i=1;i<NoC;i++){
	ofs << setw(6) << insysdelay[i]-insysdelay[min_isd_ind];
    }
    ofs << endl <<  "---- inter-system delay flow (ns/s) ----" <<  endl;
    for(int i=1;i<NoC;i++){
	ofs << setw(6) << fixed << setprecision(1) << 1000000000*(float)((currentmarked[1][i] - prevmarked[1][i])-(currentmarked[0][i] - prevmarked[0][i]))
	/(currentmarked[1][i]-prevmarked[1][i]);
    }

    
    ofs << endl;
    ofs.close();

    std::ofstream ofs2("stat2.file", std::ofstream::trunc);
    


    ofs2 << endl << "-------- coincidences between claster pairs statistics (WR) --------" << endl;

	for(int j=1;j!=NoC;j++){
	    for(int k=1;k!=NoC;k++){
		if(clap_stat[0][j][k])ofs2 << setw(8) << clap_stat[0][j][k];
		else ofs2 << "        ";
	    }
	    ofs2 << endl;
	}
	
    ofs2 << "-------- coincidences between claster pairs statistics (MSU) --------" << endl;

	for(int j=1;j!=NoC;j++){
	    for(int k=1;k!=NoC;k++){
		if(clap_stat[1][j][k])ofs2 << setw(8) << clap_stat[1][j][k];
		else ofs2 << "        ";
	    }
	    ofs2 << endl;
	}
    ofs2 << "---- minimal difference statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    ofs2 << setw(8) << min_diff_stat[k][i];
	}
	ofs2 << endl;
    }
    ofs2 << "---- wrong differences statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    ofs2 << setw(8) << wrong_diff_stat[k][i];
	}
	ofs2 << endl;
    }
    
    ofs2 << "---- no mark statistics ----" << endl;
    for(int k=0; k<2; k++){
	for(int i=1; i<NoC; i++){
	    ofs2 << setw(8) << no_mark_stat_cum[k][i];
	}
	ofs2 << endl;
    }
    
    ofs2 << "---- wrong incoming sequence statistics ----" << endl;
    for(int k=0; k<2; k++){
	for(int i=1; i<NoC; i++){
	    ofs2 << setw(8) << ws_stat[k][i];
	}
	ofs2 << endl;
    }
    
    ofs2 << "---- bn array statistics ----" << endl;
    for(int k=0; k<2; k++){
	for(int i=0; i<33; i++){
	    ofs2 << bn_array[k][i] << " ";
	}
	ofs2 << endl;
    }

    ofs2 << "---- evtd_fl count = " << evtd_fl_count  << " ----" << endl;

    ofs2 << "---- event time difference statistics (us) ----" << endl;

    for(int j=0;j<32;j++)swar3[0][j] = 2;
    for(int k=0; k<2; k++){
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		if(evtd[k][i][j]>maxevtd[k][i])maxevtd[k][i]=evtd[k][i][j];
		if(evtd_fl[k][i][j]>maxevtd_fl[k][i])maxevtd_fl[k][i]=evtd_fl[k][i][j];

		temp_val = evtd[k][i][j]/10;
		temp_sw=2;
		while(temp_val){
		    temp_val=temp_val/10;
		    temp_sw++;
		}
		if(swar3[0][j]<temp_sw)swar3[0][j]=temp_sw;
	    }
	}
    }

    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		ofs2 << "\e[38;5;" << to_string((unsigned int)rgbscalar((unsigned int)evtd[k][i][j],(unsigned int)maxevtd[k][i])) << "m";
		ofs2 << setw(swar3[0][j]) << evtd[k][i][j];
	    }
	    ofs2 << "\e[0m" << endl;
	}
	ofs2 << endl;
    }

    evtd_fl_count++;
    if(evtd_fl_count >= 60){
	for(int i=1;i<NoC;i++){
	    for(int j=0;j<32;j++){
		ofs3 << "\e[38;5;" << to_string((unsigned int)rgbscalar((unsigned int)evtd_fl[0][i][j],(unsigned int)maxevtd_fl[0][i])) << "mX";
		ofs4 << "\e[38;5;" << to_string((unsigned int)rgbscalar((unsigned int)evtd_fl[1][i][j],(unsigned int)maxevtd_fl[1][i])) << "mX";
		evtd_fl[0][i][j] = 0;
		evtd_fl[1][i][j] = 0;
	    }
	    maxevtd_fl[0][i] = 1;
	    maxevtd_fl[1][i] = 1;
	    ofs3 << "\e[0m" << " ";
	    ofs4 << "\e[0m" << " ";
	}
	char strtime[] = "YYYY-MM-DD HH:MM:SS\x0";
	time_t theTime = time(NULL);
	struct tm *aTime = localtime(&theTime);
	sprintf(strtime,"%04d-%02d-%02d %02d:%02d:%02d",aTime->tm_year+1900,aTime->tm_mon+1,aTime->tm_mday,aTime->tm_hour,aTime->tm_min,aTime->tm_sec);
	ofs3 << strtime << endl;
	ofs4 << strtime << endl;
	evtd_fl_count = 0;
    }

    ofs2 << endl;
    ofs2.close();

    pair_diff_max = 2;
    for(int i=1;i<NoC;i++){
	for(int j=1;j<NoC;j++){
	    for(int l=0;l<2*range;l++){
		if(pair_diff_max < pair_diff_stat[0][i][j][l]) pair_diff_max = pair_diff_stat[0][i][j][l];
	    }
	}
    }

    std::ofstream ofss("diffhisto.file", std::ofstream::trunc);

	for(int i=1;i<NoC;i++){
	    for(int j=i+1;j<NoC;j++){
		    for(int l=range-1;l>=0;l--){
			if(pair_diff_stat[0][j][i][l]) ofss << "\e[38;5;" << to_string((int)rgbscalar(pair_diff_stat[0][j][i][l],pair_diff_max)) << "mX";
			else ofss << " ";
		    }
		    ofss << "\e[0m" << right << setw(2) << i << "." << left << setw(2) << j << " ";
		    for(int l=0;l<range;l++){
			if(pair_diff_stat[0][i][j][l]) ofss << "\e[38;5;" << to_string((int)rgbscalar(pair_diff_stat[0][i][j][l],pair_diff_max)) << "mX";
			else ofss << " ";
		    }
		    ofss << "\e[0m" << endl;
	    }
	}
	// ---- calculate normalized for each cluster pair ----
	ofss << " ---- Normalized for each cluster pair ----" << endl;
	int minind;
	unsigned int minsq_sum;
	
	for(int i=1;i<NoC;i++){
	    for(int j=i+1;j<NoC;j++){
		    minind = 400;
		    minsq_sum = std::numeric_limits<int>::max();
		    pair_diff_max = 2;
		    
		    for(int l=0;l<2*range;l++){
			if(pair_diff_max < pair_diff_stat[0][j][i][l]) pair_diff_max = pair_diff_stat[0][j][i][l];
		    }
		    for(int l=0;l<2*range;l++){
			if(pair_diff_max < pair_diff_stat[0][i][j][l]) pair_diff_max = pair_diff_stat[0][i][j][l];
		    }
		    for(int l=range-1;l>=0;l--){
			if(pair_diff_stat[0][j][i][l]) ofss << "\e[38;5;" << to_string((int)rgbscalar(pair_diff_stat[0][j][i][l],pair_diff_max)) << "mX";
			else ofss << " ";
		    }
		    ofss << "\e[0m" << right << setw(2) << i << "." << left << setw(2) << j << " ";
		    for(int l=0;l<range;l++){
			if(pair_diff_stat[0][i][j][l]) ofss << "\e[38;5;" << to_string((int)rgbscalar(pair_diff_stat[0][i][j][l],pair_diff_max)) << "mX";
			else ofss << " ";
		    }
		    // ---- find offset index ----
		    for(int l=0;l<2*range;l++){
			for(int k=0;k<2*range-l;k++){
			    sq_sum[l] = sq_sum[l] + pow((int)((int)pair_diff_stat[0][i][j][l+k]-pair_diff_stat[0][j][i][k]),2);
			}
			for(int k=2*range-l;k<2*range;k++){
			    sq_sum[l] = sq_sum[l] + pow((int)((int)0-pair_diff_stat[0][j][i][k]),2);
			}
		    }
		    for(int l=0;l<2*range;l++){
			for(int k=0;k<2*range-l;k++){
			    sq_sum[l+2*range] = sq_sum[l+2*range] + pow((int)((int)pair_diff_stat[0][i][j][k]-pair_diff_stat[0][j][i][l+k]),2);
			}
			for(int k=2*range-l;k<2*range;k++){
			    sq_sum[l+2*range] = sq_sum[l+2*range] + pow((int)((int)pair_diff_stat[0][i][j][k]),2);
			}
		    }
		    for(int l=0;l<range*2*2;l++){
			if(minsq_sum>sq_sum[l]){
			    minsq_sum = sq_sum[l];
			    minind = l;
			}
			sq_sum[l] = 0;
		    }
		    if(minind>=range*2 && minind<400)minind = -(minind-2*range);
		    
		    
		    ofss << "\e[0m ";
		    ofss << right << setw(6) << (int)minind;
		    //ofss << setw(9) << fixed << setprecision(1) << (float)mean_pair_diff[0][j][i]/clap_stat[0][j][i];
		    //ofss << setw(9) << fixed << setprecision(1) << (float)mean_pair_diff[0][i][j]/clap_stat[0][i][j];
		    ofss << endl;
		    
	    }
	}
	
    ofss.close();
    
    std::ofstream ofsd("insysd.file", std::ofstream::trunc);
    ofsd << " ---- Inter-system concidence deltha sum (ns) ----" << endl;
    for(int i=0;i<NoC;i++){
	for(int k=0;k<NoC;k++){
	    //insys_coin_deltha = sc[i][k].sum;
	    if(sc[i][k].sum!=0)ofsd << setw(6) << fixed << setprecision(1) << (float)sc[i][k].sum / sc[i][k].cnt;
	    else ofsd << "      ";
	}
	ofsd << endl;
    }
    ofsd << " ---- Inter-system concidence deltha cnt ----" << endl;
    for(int i=0;i<NoC;i++){
	for(int k=0;k<NoC;k++){
	    if(sc[i][k].cnt!=0)ofsd << setw(6) << sc[i][k].cnt;
	    else ofsd << "      ";
	}
	ofsd << endl;
    }
    
    ofsd.close();
    
}

void print_stat(int signal){
    PrintStats();
}

time_t epochadd(int days, int hours, int ltdiffsec, int cl){
	time_t t = time(NULL);
	struct tm *tmp = gmtime(&t);
	if (tmp == NULL) {
	    cout << "gmtime error" << endl;;
	}
	tmp->tm_sec = 0;
	tmp->tm_min = 0;
	if(tmp->tm_hour==hours||tmp->tm_hour-hours==1||hours-tmp->tm_hour==1){
	    tmp->tm_hour = 0;
	    return (mktime(tmp) - days*86400 + ltdiffsec);
	}
	if(tmp->tm_hour-hours==23){
	    cout << "PC clock is in LATE" << endl;
	    tmp->tm_hour = 0;
	    return (mktime(tmp) - days*86400 + 86400 + ltdiffsec);
	}
	if(hours-tmp->tm_hour==23){
	    cout << "PC clock is in HURRY" << endl;
	    tmp->tm_hour = 0;
	    return (mktime(tmp) - (days*86400) - 86400 + ltdiffsec);
	}
	cout << "Something wrong with PC clock! epoch = " << mktime(tmp) << " days = " << days << " hours = " << hours << " @Cluster_ip = " << cl << endl;
	cout << "Something wrong with PC clock! tmp->tm_hour = " << tmp->tm_hour << " lt diff(sec) = " << ltdiffsec << endl;
	tmp->tm_hour = 0;
	return (mktime(tmp) - (days*86400));
}

void thread_proc(int tnum, thread_conf* &pconf) {
    string s;
    int ret;
    switch (pconf->tfunc){
    case 6:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "WR file reader (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = readwrfile(pconf, pconf->p_fifo2, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "WR file reader (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 5:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "Reader for version v.3 (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = udplstn_v3(pconf->p_fifo2, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "Reader for version v.3 (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 4:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "Reader for version v.2 (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = udplstn_v2(pconf->p_fifo2, &pconf->t_stop_signal);	
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "Reader for version v.2 (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 3:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.3 (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = udplstn_v4(pconf, pconf->p_fifo2, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.3 (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 2:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for MSU forwarder (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = rawlstn_v3(pconf, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for MSU forwarder (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 1:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.2 (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = rawlstn_v2(pconf, pconf->p_fifo2, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.2 (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    case 0:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.1 (port=" << pconf->tfunc << ") started." << endl;
	}
	ret = rawlstn_v1(pconf, pconf->p_fifo2, &pconf->t_stop_signal);
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "RAW Reader for version v.1 (port=" << pconf->tfunc << ") stopped with value " << ret << endl;
	}
    break;
    default:
	{
	    lock_guard<mutex> lock(io_mtx_log);
	    cout << "Unknown version or port number. Exit." << endl;
	    return;
	}
    break;
    }
}

int main(int argc, char *argv[]) {

	if(argc <= 1)cout << endl << "Usage:" << endl <<
		argv[0] << " [-s <FILESIZE>] [-f <MAXFILES>] [-t <PAUSE>]" << endl << endl <<
		"    FILESIZE - Aprrox. filesize in lines. Default value is " << FILESIZE << endl <<
		"               Zero means write to one file. " << endl <<
		"    MAXFILES - Number of files after creating program ends." << endl <<
		"               Zero equal infinity. Default " << MAXFILES << endl <<
		"    PAUSE    - Time in microseconds between clearing buffers" << endl <<
		"               of threads. Default is " << PAUSE << endl << endl;
	char outstr[12];
	//time_t t;
	struct tm *tmp;
	const char* fmt = "%T";
	//const char* fmt = "%Y %m-%d %H-%M-%S %a";
	bool rtf = false;
	bool nar = true;
	bool isd = false;
	bool isdd = false;
	bool mafl = true;  //mark flag
	
	string iface = "";
	
	queue<strplus> *fifo2;
	//vector<strplus> vv[2];
	
	//time_t epoch;

	

	//if (strftime(outstr, sizeof(outstr), fmt, tmp) == 0) { 
	//    fprintf(stderr, "strftime returned 0");
	//    exit(EXIT_FAILURE); 
	//}

	//printf("divide ex: %d\n", ((54+24)-54)%24);

	//printf("%s\n", outstr);
	//printf("t1: %ld\n", t);
	//printf("t2: %ld\n", epoch);
	//printf("div %d\n",86399%86400);
	

	unsigned int maxfiles = MAXFILES;
	unsigned int filesize = FILESIZE;
	unsigned int us_pause = PAUSE;
	unsigned int dbg = 0;
	//init_clano();
	__u8 wr_clano[256] = {0};
	__u8 msu_clano[256] {0};
	const __u8 *clano[2];
	//void init_clano(void){
	//fill( std::begin( wr_clano ), std::end( wr_clano ), 0 );
	wr_clano[19] = 1;
        wr_clano[20] = 2;
	wr_clano[21] = 3;
	wr_clano[24] = 4;
	wr_clano[26] = 5;
	wr_clano[27] = 6;
	wr_clano[29] = 7;
	wr_clano[31] = 8;
	wr_clano[32] = 9;
	wr_clano[33] = 10;
	wr_clano[34] = 11;
	wr_clano[35] = 12;
	wr_clano[36] = 13;
	wr_clano[37] = 14;

	//fill( std::begin( msu_clano ), std::end( msu_clano ), 0 );
	msu_clano[1] = 1;
	msu_clano[20] = 2;
	msu_clano[21] = 3;
	msu_clano[22] = 4;
	msu_clano[23] = 5;
	msu_clano[24] = 6;
	msu_clano[25] = 7;
	msu_clano[26] = 8;
	msu_clano[27] = 9;
	msu_clano[28] = 10;
	msu_clano[29] = 11;
	msu_clano[30] = 12;
	msu_clano[31] = 13;
	msu_clano[32] = 14;
    
	clano[0] = wr_clano;
	clano[1] = msu_clano;
	//nd[0] = wr_nd;
	//nd[1] = msu_nd;
//}
	
	//nd[0] = &wr_nd[0];
	//nd[1] = &msu_nd[0];
	
	vector<int> qgrosh[NoC];
	unsigned int grohi[NoC];  //   group of hits
	unsigned int hitseq[NoC];
	unsigned int hs;
	//unsigned int clap_stat[2][NoC][NoC] = {0};
	
	//long long insysdelay[NoC] = {0};
	//long long insysdelayns[NoC] = {0};
	
	//for(int i=0;i!=2;i++){
	    //for(int j=0;j!=NoC;j++){
		//for(int k=0;k!=NoC;k++){
		    //clap_stat[i][j][k]=0;
		//}
	    //}
	//}

	unsigned int show_mlt[2] = {0};
	int ni_cl = 0;
	int nhits;
	int window = 6000;
	__u32 chans = 0;
	__u32 chmask = CHMASK;
	unsigned long long diff_nsec;
	unsigned long long fhig_sec, fhig_nsec; //timestamp of the first hit in group (timestamp of group)
	__u8 concol = 16;
	__u8 ticol = 16;
	__u8 emcol[NoC] = {0};
	
	//bool msu_tf = false;

	int argc_g;
	char **argv_g;
	argc_g = argc;
	argv_g = argv;
	for(unsigned int argind = 0; argind < argc; argind++){
		if(strcmp(argv[argind],"-s")==0){
			argind++;
			filesize = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-f")==0){
			argind++;
			maxfiles = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-t")==0){
			argind++;
			us_pause = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-mlt")==0){
			argind++;
			show_mlt[0] = atoi(argv[argind]);
			show_mlt[1] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-mask")==0){
			argind++;
			chmask = atoi(argv[argind]);
			if(chmask==2)vsize = 5;
			continue;
		}
		if(strcmp(argv[argind],"-r")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 0;
			ptconf->src = 0;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[0] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-msu")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 1;
			ptconf->src = 1;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[1] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-fwd")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 2;
			ptconf->src = 1;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT = 1;
			continue;
		}
		if(strcmp(argv[argind],"-mu")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 3;
			ptconf->src = 1;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[1] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-wr2")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 4;
			ptconf->src = 0;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[0] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-wr3")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 5;
			ptconf->src = 0;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[0] = atoi(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-file")==0){
			argind++;
			iface = string(argv[argind]);
			ptconf = new thread_conf(NT);
			ptconf->tfunc = 6;
			ptconf->src = 0;
			ptconf->iface_name = iface;
			ptc.push_back(ptconf);
			NT++;
			argind++;
			show_mlt[0] = atoi(argv[argind]);
			continue;
		}
		
		if(strcmp(argv[argind],"-i")==0){
			argind++;
			iface = string(argv[argind]);
			continue;
		}
		if(strcmp(argv[argind],"-rtf")==0){
			rtf=true;
			continue;
		}
		if(strcmp(argv[argind],"-wide")==0){
			nar=false;
			continue;
		}
		if(strcmp(argv[argind],"-isd")==0){
			isd=true;
			continue;
		}
		if(strcmp(argv[argind],"-isdd")==0){
			isdd=true;
			continue;
		}
		if(strcmp(argv[argind],"-nomarks")==0){
			mafl=false;
			continue;
		}
	}

    signal(SIGINT, sigint_handler);
    signal(SIGTERM, sigint_handler);
    signal(SIGUSR1, print_stat);

    double rate = 0 ;

    int ltd;
    time_t t = time(NULL);
    ltd = mktime(localtime(&t)) - mktime(gmtime(&t));
    cout << "Local time differnce (int) = " << ltd << " sec (" << (double)ltd/3600 << " hours)" << endl;

    ofs3 << "New session starts @ " << gmtime(&t) << " GMT" << endl;
    ofs4 << "New session starts @ " << gmtime(&t) << " GMT" << endl;

    //---- creating queues ----
    
    fifo2 = new queue<strplus>[NT+1];
    
    ptconf = new thread_conf(NT);
    ptc.push_back(ptconf);

    for(int i=0;i<=NT;i++){
	ptc[i]->p_fifo2 = &fifo2[i];
    }
	
    int wt_stat[NoC];
    unsigned long long ev_stat[NoC][4];
    //unsigned long long last_ev[2][9][4];
    unsigned int coin_ev[2][NoC]; //current coincidence events
    unsigned int last_co[2][NoC]; //last concidence number every check cycle
    //unsigned int co_stat[2][NoC]; //coinsidence status line

    for(int i=0;i<NoC;i++){
	
	co_stat[0][i]=1;
	co_stat[1][i]=1;
	coin_ev[0][i]=0;
	coin_ev[1][i]=0;
	last_co[0][i]=0;
	last_co[1][i]=0;
        for(int j=0;j<4;j++){
    	    ev_stat[i][j]=0;
    	}
    }
    

    for(int i=0;i<NoC;i++){
	wt_stat[i]=0;
    }
    
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
    	    for(int j=0;j<33;j++)iv_ar[k][i][j]=0;
	}
    }
    
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
	    nun_stat[k][i]=0;
	    mlt_stat[k][i]=0;
	    for(int j=0;j<32;j++){
		nnd_stat[k][i][j]=0;
	    }
	}
    }
    
    for(int i=0;i<NoC;i++){
	diff_nsec_stat[i]=0;
    }
    
    for(int k=0;k<NoC;k++){
	for(int i=0;i<NoC;i++){
    	    sc[k][i].sum=0;
    	    sc[k][i].cnt=0;
	}
    }
    
    unsigned int nnd_stat_flag[2] = {0};
    unsigned int nnd_stat_flag_cl[2][NoC] = {0};
    

    cout << "---- color test (time window scale, us)----\n";
    for(int i=0;i<=20000;i=i+1000){
	cout << "\e[38;5;" << to_string((int)rgbscalar(i,20000)) << "m" << i/1000/*(int)rgbscalar(i,20000)*/ << "us\e[0m ";
    }
    cout << endl;

    printf("Start on interface %s ", iface.c_str());

    cout << endl;
    cout.flush();
    sched_param sch_params;
    sch_params.sched_priority = 70;
    
    printf("Number of threds: %d\n", NT);

    //---- create vector of threads ----
    vector<thread> threads;
    for(int i=0;i<NT;i++){
        thread thr(thread_proc, i, ref(ptc[i]));
        threads.emplace_back(move(thr));
    }

	//---- variables are used for file writing ----
    int w_len;
    int fww;

    unsigned long long nnss, vnnss;
    char timefilename[] = "YYYYMMDDhhmmss.XXXXXX";
    unsigned int fifo_count = 0;
    unsigned int cycles_count = 0;
    unsigned int ne_cycles_count[NoC] = {0};
    unsigned int filesize_count;
    unsigned int at_count = 30000000/us_pause;
    unsigned int em_at_count = 60000000/us_pause;
    unsigned int files_count = 0;
    //for(int i=0;i<NoC;i++)doubled[i]=0;
    time_t noev_t1 = time(NULL);
    time_t noev_t2;
    
    unsigned int /*i0=0, i1=0, */ b0a=0, b1a=0, b0b=0, b1b=0;
    unsigned int i0a=0, i1a=0;
    unsigned int i0b=0, i1b=0;
    int fum_i1b=0, fum_i0a=0;
    int lm_i0=0, lm_i1=0;
    
    unsigned int b[2][NoC] = {{0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0}};
    int cc[NoC] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    int total=0;
    int marks=0;
    //int marks5[2][5] = {{0,0,0,0,0},{0,0,0,0,0}};
    int no_mark_stat[2][NoC] = {{0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0}};
    //unsigned int no_mark_stat_cum[2][NoC] = {0};
    unsigned int mtr[2] = {0,0};
    int clcc=0;
    unsigned int temp_nsec[2][NoC], temp_sec[2][NoC];
    unsigned long long temp_ssnn[2][NoC] = {{0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0}};
    
    unsigned int ltmtt[2][NoC] = {{0,0,0,0,0,0,0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0,0,0,0,0,0,0}};
    
    int vsize_b = 1<<vsize;
    struct strplus temp_stt;
    temp_stt.sec=time(NULL)-vsize_b;
    temp_stt.nsec=0;
    temp_stt.diff=2;
    temp_stt.cl_ip=0;
    temp_stt.chid=0;
    
    unsigned int delay;
    
    cout << "vv0 vv1 cap = " << vv[0].capacity() << " " << vv[1].capacity() << endl;
    vv[0].reserve(vsize_b*2);
    vv[1].reserve(vsize_b*2);
    cout << "vv0 vv1 cap = " << vv[0].capacity() << " " << vv[1].capacity() << endl;
    for(int i = 0; i<vsize_b; i++){
	temp_stt.nsec++;
	vv[0].push_back(temp_stt);
	temp_stt.nsec++;
	vv[1].push_back(temp_stt);
    }
    cout << "vv0 vv1 cap = " << vv[0].capacity() << " " << vv[1].capacity() << endl;
    cout << "vv0 vv1 size = " << vv[0].size() << " " << vv[1].size() << endl;
    cout << "vv0 vv1 max_size = " << vv[0].max_size() << " " << vv[1].max_size() << endl;
    
    list<strplus> ll;
    list<strplus>::iterator lli;
    strplus sstt;
    lli = ll.begin();
    for(int i = 0; i!=10;i++){
	sstt.sec=i;
	ll.insert(ll.begin(),sstt);
	cout << i << ":" << lli->sec << endl;
	//lli++;
    }
    
    cout << "list size = " << ll.size() << endl;
    
    for(lli = ll.begin(); lli!=ll.end();lli++){
	cout << ":" << lli->sec << endl;
    }
    
    sstt.sec=888;
    lli = ll.begin();
    lli++;
    ll.insert(lli,sstt);
    
    cout <<"---"<<endl;
    
    for(lli = ll.begin(); lli!=ll.end();lli++){
	cout << ":" << lli->sec << endl;
    }
    
    
    cout << "list size = " << ll.size() << endl;
    
    unsigned int data = 1;

    //---- start cycle for new file ----
    while(!m_stop_signal && data){
	if(ptc[0]->tfunc==2){
	    this_thread::sleep_for(chrono::microseconds(us_pause));
	    //usleep(us_pause);
	    continue;
	}
	gettimefilename(timefilename);
	if ((fww = open(timefilename,  O_WRONLY|O_CREAT|O_TRUNC, S_IRUSR|S_IWUSR|S_IRGRP|S_IWGRP|S_IROTH)) <= 0 ){
		cout << "Error open file." <<endl;
	}
	filesize_count = 0;
	files_count++;
	//---- swap, reading and clear buffer ----
	while(!m_stop_signal && (!filesize||filesize_count<filesize)){
	    cycles_count++;
	    for(int i=1;i<NoC;i++)ne_cycles_count[i]++;
	    usleep(us_pause);
	    
	    for(int j=0;j<NT;j++){
		{  //lock when swap pointers to fifos
		    //lock_guard<recursive_mutex> locker(io_mtx_r);
		    lock_guard<mutex> lock(io_mtx_data);
		    swap(ptc[j]->p_fifo2, ptc[NT]->p_fifo2);
		    //swap(ptc[j]->p_fifo2, ptc[j]->p_fifo1);
		}
		
		data = data & ptc[j]->p_fifo2->size();
		
		while(!ptc[NT]->p_fifo2->empty()){
		// ---- apply time format ----
		    if(ptc[j]->src==1)ptc[NT]->p_fifo2->front().sec = ptc[NT]->p_fifo2->front().sec + epochadd(ptc[NT]->p_fifo2->front().days,ptc[NT]->p_fifo2->front().hours,ltd,ptc[NT]->p_fifo2->front().cl_ip);
		    else ptc[NT]->p_fifo2->front().sec = ptc[NT]->p_fifo2->front().sec - 37;
		    fifo_count++;
		    
		///if(wtf){
		//	w_len = write(fww, ptc[NT]->p_fifo2->front().str.c_str(), ptc[NT]->p_fifo2->front().str.length());
		//	filesize_count++;
		//    }

		    chans = 1 << ptc[NT]->p_fifo2->front().chid;

		//---- apply cable differences ----
		    if(ptc[NT]->p_fifo2->front().nsec>=cabshi[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]])
			ptc[NT]->p_fifo2->front().nsec = ptc[NT]->p_fifo2->front().nsec-cabshi[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]];
		    else{
			ptc[NT]->p_fifo2->front().sec--;
			ptc[NT]->p_fifo2->front().nsec = 1000000000-cabshi[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]+ptc[NT]->p_fifo2->front().nsec;
		    }
		// ---- fill wrong time statistics ----
		    if(ptc[NT]->p_fifo2->front().sec<noev_t1-60 || ptc[NT]->p_fifo2->front().sec>noev_t1+300){
			wt_stat[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]++;
			//ptc[NT]->p_fifo2->front().unique = false;
		    }
		// ---- fill event counters ----
		    ev_stat[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid]++;

		// ---- sort and fill v-buffer ----
		    if(ptc[NT]->p_fifo2->front().pol && (chans&chmask) && clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]){
			nnss = (unsigned long long)ptc[NT]->p_fifo2->front().sec << 30 | ptc[NT]->p_fifo2->front().nsec;
			iv = vv[ptc[j]->src].size();
			av = 0;
			while ((iv)&&(nnss<=((unsigned long long)vv[ptc[j]->src][iv-1].sec << 30 | vv[ptc[j]->src][iv-1].nsec))){
			    iv--; av++;
			    if((ptc[NT]->p_fifo2->front().cl_ip==vv[ptc[j]->src][iv].cl_ip)){
				ws_stat[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]++;
			    }
			    if(
				(ptc[NT]->p_fifo2->front().cntr==vv[ptc[j]->src][iv].cntr)&&
				(ptc[NT]->p_fifo2->front().cl_ip==vv[ptc[j]->src][iv].cl_ip)&&
				(ptc[NT]->p_fifo2->front().chid==vv[ptc[j]->src][iv].chid)&&
				(nnss==((unsigned long long)vv[ptc[j]->src][iv].sec << 30 | vv[ptc[j]->src][iv].nsec))
			    ){
				nun_stat[j][clano[ptc[j]->src][vv[ptc[j]->src][iv].cl_ip]]++;
				ptc[NT]->p_fifo2->front().unique = false;
			    }
			}
		    //---- fill dive depth histo ----
			iv_ar[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][av&0x0000001F]++;
			if(av>>5){
			    iv_ar[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][31]++;
			    if(iv_ar[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][32]<av)iv_ar[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][32] = av;
			}
			
			if(ptc[NT]->p_fifo2->front().unique)
			    temp_diff = (__u64)((__u64)ptc[NT]->p_fifo2->front().sec*1000000000 + ptc[NT]->p_fifo2->front().nsec)
				- last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
				
			/*
			if(temp_diff > 500000000){
			    cout << "temp_diff > 0.5s !!!! ";
			    cout << j << ":"  << (int)clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip] << ":" << (int)ptc[NT]->p_fifo2->front().chid;
			    cout << " ip:" << (int)ptc[NT]->p_fifo2->front().cl_ip;
			    cout << " lt:" << last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
			    cout << " t:" << (__u64)ptc[NT]->p_fifo2->front().sec*1000000000 + ptc[NT]->p_fifo2->front().nsec;
			    cout << " iv:" << iv;
			    cout << " lc:" << last_c[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
			    cout << " c:" << ptc[NT]->p_fifo2->front().cntr;
			    cout << endl;
			}
			*/
			
			
			
			

			if(ptc[NT]->p_fifo2->front().unique && ptc[j]->src==0 && dL[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]] && temp_diff > dL[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]] && temp_diff < dU[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]){
			    if(temp_diff<dmin[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]])dmin[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]=temp_diff;
			    if(temp_diff>dmax[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]])dmax[clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]=temp_diff;
			    ptc[NT]->p_fifo2->front().unique = false;
			}
			
			//---- check last time of buffer vv must be more then first time in buffer vv ----
			if((__u64)((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec)
			    < temp_ssnn[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]){
			    cout << "current time < last deleted time !!! "
			    << (int)ptc[j]->src << ":"
			    << (int)clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip] << ":"
			    << (int)ptc[NT]->p_fifo2->front().chid
			    << endl;
			    ptc[NT]->p_fifo2->front().unique = false;
			}else{
			    delay = ((__u64)((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec)
			    - temp_ssnn[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]) / 1000000000;
			}
			
			if(ptc[NT]->p_fifo2->front().unique){
			
			    if(iv==vv[ptc[j]->src].size()){
				vv[ptc[j]->src].push_back(ptc[NT]->p_fifo2->front());
			    }else{
				vv[ptc[j]->src].insert(vv[ptc[j]->src].begin()+iv,ptc[NT]->p_fifo2->front());
			    }
			    if(last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid]
				> (__u64)((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec)){
				
				ltmtt[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]]++;
				
				//if(iv==vv[ptc[j]->src].size())vv[ptc[j]->src].push_back(ptc[NT]->p_fifo2->front());
				//else vv[ptc[j]->src].insert(vv[ptc[j]->src].begin()+iv,ptc[NT]->p_fifo2->front());
				/*
				cout << "last_t > t !!!";
				cout << (int)ptc[j]->src << ":"  << (int)clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip] << ":" << (int)ptc[NT]->p_fifo2->front().chid;
				cout << " ip:" << (int)ptc[NT]->p_fifo2->front().cl_ip;
				cout << " lt:" << last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
				cout << " t:" << (__u64)ptc[NT]->p_fifo2->front().sec*1000000000 + ptc[NT]->p_fifo2->front().nsec;
				cout << " iv:" << iv;
				cout << " lc:" << last_c[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
				cout << " c:" << ptc[NT]->p_fifo2->front().cntr;
				*/
				/*
				if(last_c[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid] > ptc[NT]->p_fifo2->front().cntr){
				    cout << "last counter > current couter !!!! ";
				    cout << j << ":"  << (int)clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip] << ":" << (int)ptc[NT]->p_fifo2->front().chid;
				    cout << " ip:" << (int)ptc[NT]->p_fifo2->front().cl_ip;
				    cout << " lt:" << last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
				    cout << " t:" << (__u64)ptc[NT]->p_fifo2->front().sec*1000000000 + ptc[NT]->p_fifo2->front().nsec;
				    cout << " iv:" << iv;
				    cout << " lc:" << last_c[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid];
				    cout << " c:" << ptc[NT]->p_fifo2->front().cntr;
				    cout << endl;
				}
				*/
				
				//cout << endl;
				
				int kk=iv-1;
				
				//cout << " iv:" << iv;
				
				while(kk>0 && // kk>=0 ---> k>0
				    !(clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]==clano[ptc[j]->src][vv[ptc[j]->src][kk].cl_ip]
				    && ptc[NT]->p_fifo2->front().chid==vv[ptc[j]->src][kk].chid)
				    ){
					kk--;
				}
				//cout << " kk_d:" << kk;
				//cout << " t_d:" << ((__u64)vv[ptc[j]->src][kk].sec * 1000000000 + vv[ptc[j]->src][kk].nsec);
				
				if(iv)vv[ptc[j]->src][iv].diff = ((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec)
				    - ((__u64)vv[ptc[j]->src][kk].sec * 1000000000 + vv[ptc[j]->src][kk].nsec);
				
				//vv[ptc[j]->src][kk].diff2 = vv[ptc[j]->src][iv].diff;
				
				kk=iv+1;
				while(kk<vv[ptc[j]->src].size() &&
				    !(clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]==clano[ptc[j]->src][vv[ptc[j]->src][kk].cl_ip]
				    && ptc[NT]->p_fifo2->front().chid==vv[ptc[j]->src][kk].chid)
				    ){
					kk++;
				}
				//cout << " kk_u:" << kk;
				//cout << " t_u:" << ((__u64)vv[ptc[j]->src][kk].sec * 1000000000 + vv[ptc[j]->src][kk].nsec);
				vv[ptc[j]->src][kk].diff = ((__u64)vv[ptc[j]->src][kk].sec * 1000000000 + vv[ptc[j]->src][kk].nsec)
				    - ((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec);
				
				//vv[ptc[j]->src][iv].diff2 = vv[ptc[j]->src][kk].diff;
				    
				//cout << endl;
			    
			    }else{
			    
				//if(iv==vv[ptc[j]->src].size())vv[ptc[j]->src].push_back(ptc[NT]->p_fifo2->front());
				//else vv[ptc[j]->src].insert(vv[ptc[j]->src].begin()+iv,ptc[NT]->p_fifo2->front());
			
				//ptc[NT]->p_fifo2->front().diff = temp_diff;
				
				if(iv==vv[ptc[j]->src].size())vv[ptc[j]->src][iv-1].diff = temp_diff;
				else vv[ptc[j]->src][iv].diff = temp_diff;
				
				/*
				int kk=iv-1;
				
				while(kk>=0 &&
				    !(clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]==clano[ptc[j]->src][vv[ptc[j]->src][kk].cl_ip]
				    && ptc[NT]->p_fifo2->front().chid==vv[ptc[j]->src][kk].chid)
				    ){
					kk--;
				}
				
				vv[ptc[j]->src][kk].diff2 = temp_diff;
				*/
				
				last_t[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid]
				    = (__u64)((__u64)ptc[NT]->p_fifo2->front().sec * 1000000000 + ptc[NT]->p_fifo2->front().nsec);
			    }
			    
			    last_c[ptc[j]->src][clano[ptc[j]->src][ptc[NT]->p_fifo2->front().cl_ip]][ptc[NT]->p_fifo2->front().chid]
				= (__u64)ptc[NT]->p_fifo2->front().cntr;
			    
			    //if(iv==vv[ptc[j]->src].size())vv[ptc[j]->src].push_back(ptc[NT]->p_fifo2->front());
			    //else vv[ptc[j]->src].insert(vv[ptc[j]->src].begin()+iv,ptc[NT]->p_fifo2->front());
			    
			    
			    //if(j==0 && b0>=iv) b0=iv;
			    //if(j==1 && b1>=iv) b1=iv;
			}
		    }
		    ptc[NT]->p_fifo2->pop();
		}
		//nodata = nodata & ptc[j]->end;
	    }
	    
	    for(int j=0;j<2;j++){
		mtr[j]=0;
		
		data = data & vv[j].size();
		
		while(vv[j].size()-mtr[j]>>vsize){
		    //vsize can be zero!)
		    //vv[j].size()-mtr[j] must be >=0
		    //
		
		    for(int i=0;i<sizeof(qgrosh)/sizeof(*qgrosh);i++){
			//queue<int> zq;
			//swap(qgrosh[i],zq);
			//qgrosh[i] = queue<int>();
			qgrosh[i].clear();
			//while(!qgrosh[i].empty())qgrosh[i].pop();
		    }
		    fill( std::begin( grohi ), std::end( grohi ), 0 );
		    fill( std::begin( hitseq ), std::end( hitseq ), 0 );
		    hs=0;
		    ni_cl=1;
		    nhits=1;
		    
		    diff_nsec = (unsigned long long)(vv[j][mtr[j]+1].sec - vv[j][mtr[j]].sec) * 1000000000 + vv[j][mtr[j]+1].nsec - vv[j][mtr[j]].nsec;
		    if(diff_nsec <= window){
			coin_ev[j][clano[j][vv[j][mtr[j]].cl_ip]]++;
			//clap_stat[j][clano[j][vv[j][mtr[j]].cl_ip]][clano[j][vv[j][mtr[j]+1].cl_ip]]++;
			//nhits++;
		    }

		    qgrosh[clano[j][vv[j][mtr[j]].cl_ip]].push_back(0);
		    grohi[clano[j][vv[j][mtr[j]].cl_ip]]++;
		    hs++;
		    hitseq[clano[j][vv[j][mtr[j]].cl_ip]]++;
		    
		    vv[j][mtr[j]].cl_count = ni_cl;
		    fhig_sec = vv[j][mtr[j]].sec;
		    fhig_nsec = vv[j][mtr[j]].nsec;
		    
		    //last_T[j][clano[j][vv[j][mtr[j]].cl_ip]][vv[j][mtr[j]].chid] = (unsigned long long)vv[j][mtr[j]].sec * 1000000000 + vv[j][mtr[j]].nsec;
		    
		    while(diff_nsec <= window){
			qgrosh[clano[j][vv[j][mtr[j]+1].cl_ip]].push_back(qgrosh[clano[j][vv[j][mtr[j]].cl_ip]].back() + diff_nsec);
			clap_stat[j][clano[j][vv[j][mtr[j]].cl_ip]][clano[j][vv[j][mtr[j]+1].cl_ip]]++;
			pair_diff_stat[j][clano[j][vv[j][mtr[j]].cl_ip]][clano[j][vv[j][mtr[j]+1].cl_ip]][(unsigned int)(600*(float)diff_nsec/window)]++;
			mean_pair_diff[j][clano[j][vv[j][mtr[j]].cl_ip]][clano[j][vv[j][mtr[j]+1].cl_ip]] =
			    mean_pair_diff[j][clano[j][vv[j][mtr[j]].cl_ip]][clano[j][vv[j][mtr[j]+1].cl_ip]]
			    + diff_nsec;
			nhits++;
			
			mtr[j]++;
			
			//vv[j][mtr[j]].diff = (unsigned long long)vv[j][mtr[j]].sec * 1000000000 + vv[j][mtr[j]].nsec
			//    -last_T[j][clano[j][vv[j][mtr[j]].cl_ip]][vv[j][mtr[j]].chid];
			//last_T[j][clano[j][vv[j][mtr[j]].cl_ip]][vv[j][mtr[j]].chid] = (unsigned long long)vv[j][mtr[j]].sec * 1000000000 + vv[j][mtr[j]].nsec;
			
			coin_ev[j][clano[j][vv[j][mtr[j]].cl_ip]]++;
			
			grohi[clano[j][vv[j][mtr[j]].cl_ip]]++;
			if(!hitseq[clano[j][vv[j][mtr[j]].cl_ip]]){
			    hs++;
			    hitseq[clano[j][vv[j][mtr[j]].cl_ip]]=hs;
			}

			if(grohi[clano[j][vv[j][mtr[j]].cl_ip]]==1)ni_cl++;   //do not calculate multiplicity when more than one hits on same cluster
			//nhits++;
			vv[j][mtr[j]].cl_count = ni_cl;
			diff_nsec = (unsigned long long)(vv[j][mtr[j]+1].sec - vv[j][mtr[j]].sec) * 1000000000 + vv[j][mtr[j]+1].nsec - vv[j][mtr[j]].nsec;
		    }
		    
		// ---- fill multiplicity statistics ----
		    mlt_stat[j][vv[j][mtr[j]].cl_count]++;
		    //if(vv[j][mtr[j]].cl_count >= 2){
			//for
		    //}
		    
		    if(vv[j][mtr[j]].cl_count == 2){
			
			if(j==0){
			    for(int i=1;i<NoC;i++){ //i=1 .. i<Noc ???
				if(!qgrosh[i].empty()){
				    if(qgrosh[i].front()==0)wr_init_cluster=i;
				    else wr_second_cluster_shift=(int)qgrosh[i].front();
				}
			    }
			}
			if(j==1){
			    for(int i=1;i<NoC;i++){ //i=1 .. i<Noc ???
				if(!qgrosh[i].empty()){
				    if(!qgrosh[i].front()==0){
					insys_deltha = (int)qgrosh[i].front()-wr_second_cluster_shift;
					if(insys_deltha <= 20 && insys_deltha >= -20){
					    sc[wr_init_cluster][i].sum = sc[wr_init_cluster][i].sum + insys_deltha;
					    sc[wr_init_cluster][i].cnt++;
					}
				    }
				
				}
			    }
			}
		    }
		    
		    if(show_mlt[j] && vv[j][mtr[j]].cl_count >= show_mlt[j]){
			if(rtf){
			    tmp = localtime((time_t*)&fhig_sec);
			    strftime(outstr, sizeof(outstr), fmt, tmp);
			    cout << sycolo[j] << setw(8) << outstr << colo[vv[j][mtr[j]].cl_count] << setfill(' ') << setw(3) << ni_cl << "x ";
			}else cout << sycolo[j] << setw(10) << fhig_sec << "." << setfill('0') << setw(9) << fhig_nsec << colo[vv[j][mtr[j]].cl_count] << setfill(' ') << setw(8) << ni_cl << "x   ";
			
			for(int i=1;i<sizeof(qgrosh)/sizeof(*qgrosh);i++){ //i=1 .. i<Noc ???
			    //ne_cycles_count[i]++;
			    
			    if(ne_cycles_count[i]>=em_at_count){
				ne_cycles_count[i]=em_at_count;
			    }
			    cout << "\e[";
			    if(nnd_stat_flag_cl[j][i]){
				cout << "48;5;52;";
				goto endbg;
			    }
			    if(mafl && no_mark_stat[j][i]){
				cout << "48;5;54;";
				goto endbg;
			    }
			    if(ltmtt[j][i]) cout << "48;5;22;";
		endbg:
			    cout << "38;5;";
			    if(!qgrosh[i].empty()){
				concol=rgbscalar(qgrosh[i].front(),20000);
				cout << (unsigned int)(concol);
				cout << "m";
				ne_cycles_count[i] = 0;
				if(nar){
				    cout << setw(2) << hitseq[i];
				}else{
				    cout << setw(6) << qgrosh[i].front();
				}
			    }
			    else{
				//if(nar)cout << "238m .";
				//else cout << "238m     -";
				emcol[i]=rgbscalar(ne_cycles_count[i],em_at_count);
				if(nar){
				    if(co_stat[j][i])cout << (unsigned int)(emcol[i]) << "m x";
				    else cout << (unsigned int)(emcol[i]) << "m .";
				}else{
				    if(co_stat[j][i])cout << (unsigned int)(emcol[i]) << "m     -";
				    else cout << (unsigned int)(emcol[i]) << "m     X";
				}
				
			    }
			    cout << "\e[0m";
			}
			
			ticol = rgbscalar(cycles_count,at_count);

			cout << "\E[38;5;" << (unsigned int)(ticol) << "m" << setw(4) << delay << "s" << "\E[0m";
			
			//cout << "\e[38;5;238m" << insysdelay << "s" << insysdelayns << "ns\e[0m";

			if(nhits-ni_cl)cout << setw(3) << showpos << nhits-ni_cl << noshowpos;

		    // ---- print number of founded counter differnces ----
			if (nnd_stat_flag[j]){
			    //cout << "  \e[38;5;1m" << nnd_stat_flag[j] << "\E[0m";
			    nnd_stat_flag[j]=0;
			    for(int i=0;i<NoC;i++){
				if(nnd_stat_flag_cl[j][i]) cout << " \e[38;5;1m" << nnd_stat_flag_cl[j][i] << "\E[0m";
				nnd_stat_flag_cl[j][i] = 0;
			    }
			}else{
			    cout << "\E[0m";
			}
		    // ---- print number of sort hops when wrong receivig order ----
			for(int i=1; i<NoC; i++){
				if(ltmtt[j][i])cout << " \e[38;5;2m" << ltmtt[j][i];// << "[" << i << "]\E[0m";
				ltmtt[j][i]=0;
			}
		    // ---- print number of timestamps with no match marks ----

			for(int i=1; mafl && i<NoC; i++){
				if(no_mark_stat[j][i])cout << " \e[38;5;5m" << no_mark_stat[j][i];// << "[" << i << "]\E[0m";
				no_mark_stat[j][i]=0;
			}

			cout << endl;

		    // ---- print status line ---
			if(rtf) cout << "              ";
			else cout << "                                 ";
			for(int i=1;i<NoC;i++){
			    if(nar){
				if(co_stat[0][i]&&co_stat[1][i]) cout << "\e[38;5;2m" << " ." << "\E[0m";
				else cout << "\E[5;31m" << setw(2) << i << "\E[0m";
			    }else{
				if(co_stat[0][i]&&co_stat[1][i]) cout << "\e[38;5;2m" << "     ." << "\E[0m";
				else cout << "\E[5;31m" << setw(6) << i << "\E[0m";
			    }
			}
			cout << "\r";
		    }
		    mtr[j]++;
		}
	    }
	    
		    //if(ne_cycles_count[i]>=at_count){
			//ne_cycles_count[i] = at_count;
		    //}
	    
	    // ---- rise timer, calculate and print status line ----
		    if(cycles_count >= at_count){
			
			// ---- print inter system delay ---
			if(isd){
			    if(rtf) cout << " ISD (ms) =   ";
			    else cout << " ISD (ms) =                      ";
			    for(int i=1;i<NoC;i++){
				if(nar){
				    cout << "\E[0m" << setw(2) << insysdelay[i];
				}else{
				    cout << "\E[0m" << setw(6) << insysdelay[i];
				}
			    }
			    cout << endl;
			}
			
			    //unsigned int min_isd_ind=1;
			for(int i=1;i<NoC;i++){
			    if(insysdelay[i]){
				if(insysdelay[i]<insysdelay[min_isd_ind])min_isd_ind=i;
			    }else{
				min_isd_ind=i;
			    }
			}
			
			PrintStats();
			
			for(int k=0;k<2;k++){
			    for(int i=0;i<NoC;i++){
				prevmarked[k][i] = currentmarked[k][i];
			    }
			}
			//exchangemarked = prevmarked;
			//&prevmarked[0][0] = &currentmarked[0][0];
			//&currentmarked[0][0] = exchangemrked;
			
			if(isdd){
			    if(rtf) cout << "ISDD (ms) =   ";
			    else cout << " ISDD (ms) =                      ";
			    for(int i=1;i<NoC;i++){
				if(nar){
				    cout << "\E[0m" << setw(2) << insysdelay[i]-insysdelay[min_isd_ind];
				}else{
				    cout << "\E[0m" << setw(6) << insysdelay[i]-insysdelay[min_isd_ind];
				} 
				
			    }
			    cout << endl;
			}
		    
			if(rtf) cout << "              ";
			else cout << "                                 ";
			for(int i=1;i<NoC;i++){
			    if(nar){
				if(co_stat[0][i]&&co_stat[1][i]) cout << "\e[38;5;2m" << " ." << "\E[0m";
				else cout << "\E[5;31m" << setw(2) << i << "\E[0m";
			    }else{
				if(co_stat[0][i]&&co_stat[1][i]) cout << "\e[38;5;2m" << "     ." << "\E[0m";
				else cout << "\E[5;31m" << setw(6) << i << "\E[0m";
			    }
			    
			    //co_stat[0][i]=0;
			    //co_stat[1][i]=0;
			    
			    co_stat[0][i] = coin_ev[0][i] - last_co[0][i];
			    co_stat[1][i] = coin_ev[1][i] - last_co[1][i];
			    //if(coin_ev[j][i] - last_co[j][i])co_stat[j][i] = 1;
			    //last_co[j][i] = coin_ev[j][i];
			    last_co[0][i] = coin_ev[0][i];
			    last_co[1][i] = coin_ev[1][i];
			}
			cout << "\r";
			cycles_count=0;
			//noev_t1 = time(NULL);
		    }
		    cout.flush();
	    
	    i1a=b1a;
	    unsigned int sf=0;
	    while(mafl && mtr[1] && i1a<mtr[1]+200){
		if(fum_i0a)i0a=fum_i0a;
		else i0a = b0a;
		while(vv[0].size()>1000 && i0a<vv[0].size()-1000 /* && i0<b0a+400*/){
		    if(clano[0][vv[0][i0a].cl_ip]==clano[1][vv[1][i1a].cl_ip] && vv[0][i0a].diff>vv[1][i1a].diff-10 && vv[0][i0a].diff<vv[1][i1a].diff+10){

				vv[0][i0a].mark=vv[0][i0a].mark|128;
				vv[1][i1a].mark=vv[1][i1a].mark|128;

			    insysdelay[clano[0][vv[0][i0a].cl_ip]] =  ((vv[1][i1a].nsec+((__u64)vv[1][i1a].sec*1000000000)) - (vv[0][i0a].nsec+((__u64)vv[0][i0a].sec*1000000000)));
			    currentmarked[0][clano[0][vv[0][i0a].cl_ip]] = vv[0][i0a].nsec+((__u64)vv[0][i0a].sec*1000000000);
			    currentmarked[1][clano[1][vv[1][i1a].cl_ip]] = vv[1][i1a].nsec+((__u64)vv[1][i1a].sec*1000000000);

			    b0a=i0a+1;
				if((int)i0a-lm_i0 > 15){
				    bn_array[0][31]++;
				    bn_array[0][32] = (int)i0a-lm_i0;
				    //if(((int)i0a-lm_i0) > bn_array[0][32]) bn_array[0][32] = (int)i0a-lm_i0;
				}else if (((int)i0a-lm_i0) < -15){
				    bn_array[0][1]++;
				    bn_array[0][0] = (int)i0a-lm_i0;
				    //if(((int)i0a-lm_i0) < bn_array[0][0]) bn_array[0][0] = (int)i0a-lm_i0;
				}else{
				    bn_array[0][(int)i0a-lm_i0+16]++;
				}
			    lm_i0=i0a;
			    break;
		    }else{
			if(!fum_i0a)fum_i0a = i0a;
		    }
		    i0a++;
		}
		i1a++;
	    }
	    b1a = i1a;

	    i0b=b0b;
	    while(mafl && mtr[0] && i0b<mtr[0]+200){
		if(fum_i1b)i1b=fum_i1b;
		else i1b = b1b;
		while(vv[1].size()>1000 && i1b<vv[1].size()-1000 /*&& i1<b1b+400*/){
		    if(clano[0][vv[0][i0b].cl_ip]==clano[1][vv[1][i1b].cl_ip] && vv[0][i0b].diff>vv[1][i1b].diff-10 && vv[0][i0b].diff<vv[1][i1b].diff+10){

				vv[0][i0b].mark=vv[0][i0b].mark|64;
				vv[1][i1b].mark=vv[1][i1b].mark|64;

			    b1b=i1b+1;
				if((int)i1b-lm_i1 > 15){
				    bn_array[1][31]++;
				    bn_array[1][32] = (int)i1b-lm_i1;
				    //if(((int)i1b-lm_i1) > bn_array[1][32]) bn_array[1][32] = (int)i1b-lm_i1;
				}else if ((int)i1b-lm_i1 < -15){
				    bn_array[1][1]++;
				    bn_array[1][0] = (int)i1b-lm_i1;
				    //if(((int)i1b-lm_i1) < bn_array[1][0]) bn_array[1][0] = (int)i1b-lm_i1;
				}else{
				    bn_array[1][(int)i1b-lm_i1+16]++;

				}
			    lm_i1=i1b;
			    break;
		    }else{
			if(!fum_i1b)fum_i1b = i1b;
		    }
		    i1b++;
		}
		i0b++;
	    }
	    b0b = i0b;



	    b1a = b1a-mtr[1];
	    b0b = b0b-mtr[0];
	    
	    lm_i0 = lm_i0 - mtr[0];
	    lm_i1 = lm_i1 - mtr[1];
	    
	    if(b0a > mtr[0]){
		b0a = b0a-mtr[0];
		
	    }else{
		b0a=0;

	    }
	    if(b1b > mtr[1]){
		b1b = b1b-mtr[1];
		
	    }else{
		b1b=0;
	    }

	    if(fum_i0a>mtr[0])fum_i0a=fum_i0a-mtr[0];
	    else fum_i0a = 0;
	    if(fum_i1b>mtr[1])fum_i1b=fum_i1b-mtr[1];
	    else fum_i1b = 0;

	    for(int j=0; j<2; j++){


		//---- fill event time difference statistics ----
		//unsigned int i_evtd=31;
		//while(vv[j].front().diff>=100000 && (vv[j].front().diff/1000)>>i_evtd == 0 && i_evtd>0){
		//	i_evtd--;
		//}
		//evtd[j][clano[j][vv[j].front().cl_ip]][i_evtd]++;

		unsigned int i_evtd = ((log10(vv[j].front().diff/1000))-2)/(3.5f/32);
		if(i_evtd >= 0 && i_evtd<31){
		    evtd[j][clano[j][vv[j].front().cl_ip]][i_evtd]++;
		    evtd_fl[j][clano[j][vv[j].front().cl_ip]][i_evtd]++;
		}else{
		    evtd[j][clano[j][vv[j].front().cl_ip]][31]++;
		    evtd_fl[j][clano[j][vv[j].front().cl_ip]][31]++;
		}

	    	for(int c=0; c<mtr[j]; c++){
	    	    //if(vv[j].front().mark<4)marks5[j][vv[j].front().mark]++;
		    //else marks5[j][4]++;
		    
		    if(mafl && !(vv[j].front().mark&192)){
			no_mark_stat[j][clano[j][vv[j].front().cl_ip]]++;
			no_mark_stat_cum[j][clano[j][vv[j].front().cl_ip]]++;
			/*
			// -- debug block --
			cout << j << ":" << (int)clano[j][vv[j].front().cl_ip] << " : " 
			    << vv[j].front().diff << " : " << temp_sec[j][clano[j][vv[j].front().cl_ip]] << ":" 
			    << temp_nsec[j][clano[j][vv[j].front().cl_ip]] << "-" << vv[j].front().sec << ":" << vv[j].front().nsec
			    << " m " << (int)vv[j].front().mark
			    << " bn: " << vv[j].front().bn
			    << endl;
			// -- end db --
			*/
		    }

		    temp_sec[j][clano[j][vv[j].front().cl_ip]] = vv[j].front().sec;
		    temp_nsec[j][clano[j][vv[j].front().cl_ip]] = vv[j].front().nsec;
		    
		    //if(j){
			//    if(b1a!=0)b1a--;
			//    if(b1b!=0)b1b--;
		    //}else{
			//    if(b0a!=0)b0a--;
			//    if(b0b!=0)b0b--;
		    //}
		    
		    last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid] = vv[j][0].cntr;
		    
		    temp_ssnn[j][clano[j][vv[j][0].cl_ip]] = (__u64)vv[j].front().sec*1000000000 + vv[j].front().nsec;
		    
	    	    vv[j].erase(vv[j].begin());

		    
	    	    
	    	    if(vv[j].front().diff!=((__u64)vv[j].front().sec*1000000000 + vv[j].front().nsec) - temp_ssnn[j][clano[j][vv[j][0].cl_ip]]){
	    		//cout << "diff is wrong!!! " << j << ":" <<  (int)clano[j][vv[j][0].cl_ip] << " d:" << vv[j].front().diff
	    		//<< " d-d:" << ((__u64)vv[j].front().sec*1000000000 + vv[j].front().nsec) - temp_ssnn[j][clano[j][vv[j][0].cl_ip]]
	    		//<< endl;
	    		wrong_diff_stat[j][clano[j][vv[j].front().cl_ip]]++;
	    	    }else{
	    		if(min_diff_stat[j][clano[j][vv[j].front().cl_ip]] > vv[j].front().diff ||
	    		    min_diff_stat[j][clano[j][vv[j].front().cl_ip]] < 10)
	    		    min_diff_stat[j][clano[j][vv[j].front().cl_ip]]=vv[j].front().diff;
	    	    }
	    	    
	    	    if((__u64)((__u64)vv[j].front().sec*1000000000 + vv[j].front().nsec) <= temp_ssnn[j][clano[j][vv[j][0].cl_ip]]){
	    		cout << "order is wrong!!! " << j << ":" << (int)clano[j][vv[j][0].cl_ip] << " d:" << vv[j].front().diff
	    		<< " d-d:" << ((__u64)vv[j].front().sec*1000000000 + vv[j].front().nsec) - temp_ssnn[j][clano[j][vv[j][0].cl_ip]]
	    		<< endl;
	    	    }
	    	    
	    	    /*
	    	    if(vv[j].front().mark!=3)cout << j << ":" << clano[j][vv[j].front().cl_ip] << " : " 
			    << vv[j].front().diff << " : " << temp_sec[j][clano[j][vv[j].front().cl_ip]] << ":" 
			    << temp_nsec[j][clano[j][vv[j].front().cl_ip]] << "-" << vv[j].front().sec << ":" << vv[j].front().nsec
			    << " m " << vv[j].front().mark
			    << " bn: " << vv[j].front().bn
			    << endl;
		    */
		    
		    if((vv[j][0].cntr-last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid]) != nd[j][clano[j][vv[j][0].cl_ip]]) {
			nnd_stat_flag[j]++;
			nnd_stat_flag_cl[j][clano[j][vv[j][0].cl_ip]]++;
			/*
			// -- debug block --
			cout << j << ":" << (int)clano[j][vv[j][0].cl_ip] << ":" << (int)vv[j][0].chid << " : " << vv[j][0].cntr
			<< " - " << last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid]
			<< " = " << vv[j][0].cntr - last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid]
			<< endl;
			// -- end db --
			*/
		    }
			
	    	    
	    	    if((vv[j][0].cntr-last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid])>>5)
		        nnd_stat[j][clano[j][vv[j][0].cl_ip]][31]++;
		    else		        
		        nnd_stat[j][clano[j][vv[j][0].cl_ip]][(vv[j][0].cntr-last_cnt[j][clano[j][vv[j][0].cl_ip]][vv[j][0].chid])&0x0000001F]++;
	    	}
	    }
	    	
	    
		
	}
	if(!m_stop_signal && filesize_count >= filesize){
	    close(fww);
	}
	if(maxfiles && files_count >= maxfiles){
	    sigint_handler(1);
	}
    }
    
    cout << "Sending stop signal to all threads...";
    
    //---- Send stop signal to all threads ---
    for(int i=0;i<NT;i++){
        ptc[i]->t_stop_signal.store(true);
    }
    
    cout << "done" << endl;
    cout << "Joining thredas...\n";

    //---- join threads ----
    for(auto& thr : threads) {
        thr.join();
    }
    cout << "...done" << endl;

    //---- print buffers dump ----
    cout << "-- buffers dump --" << endl;
    for(int i=0;i<=NT;i++){
	cout << "(" << fifo2[i].size() << ")b" << i << ": "; 
	while(!fifo2[i].empty()){
	    //cout << fifo2[i].front().str << " ";
	    //w_len = write(fww, fifo2[i].front().str.c_str(), fifo2[i].front().str.length());
	    fifo2[i].pop();
	}
	cout << endl;
    }
    cout << "-- size of vv --" << endl;
    for(int i=0;i<2;i++){
	cout << "Size of vv[" << i << "] = " << vv[i].size() << endl;
    }
    
    cout << "---- dive depth statistics ----" << endl;

    if(m_stop_signal)close(fww);
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
	    for(int j=0;j<32;j++){
		cout << (unsigned int)iv_ar[k][i][j] << " ";
	    }
	    cout << "(max_av = " << iv_ar[k][i][32] << ")" << endl;
	}
	cout << endl;
    }

    //for(int i=0;i<30;i++){
	//cout << (unsigned int)iv_ar[i] << " ";
    //}
    //cout << "(max_av = " << max_av << ")"<< endl;

    cout << "---- not unique records statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=1;i<NoC;i++){
	    cout << nun_stat[k][i] << " ";
	}
	cout << endl;
    }
    cout << endl;
    
    cout << "---- wrong time records statistics ----" << endl;

    for(int i=0;i<NoC;i++){
	cout << wt_stat[i] << " ";
    }
    cout << endl;
    
    cout << "---- events statistics ----" << endl;

    for(int i=0;i<4;i++){
	for(int j=0;j<NoC;j++){
	    cout << ev_stat[j][i] << " ";
	}
	cout << endl;
    }
    
    cout << "---- trigger multiplicity statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
	    cout << mlt_stat[i] << " ";
	}
	cout << endl;
    }
    
    cout << "---- dmin-dmax  statistics ----" << endl;

    for(int i=0;i<NoC;i++){
	cout << dmin[i] << " ";
    }
    cout << endl;
    for(int i=0;i<NoC;i++){
	cout << dmax[i] << " ";
    }
    cout << endl;
    
    

    cout << "---- npacks statistics ----" << endl;

    for(int i=0;i<16;i++){
	cout << npackperpacket[i] << " ";
    }
    cout << endl;
    
    
    cout << "---- counter differnces statistics ----" << endl;
    for(int k=0;k<2;k++){
	for(int i=0;i<NoC;i++){
	    for(int j=0;j<32;j++){
		cout << nnd_stat[k][i][j] << " ";
	    }
	    cout << endl;
	}
	cout << endl;
    }
    
    cout << "-------- coincidences between claster pairs statistics (WR) --------" << endl;
    cout << "\e[38;5;238m" << setw(2) << "W";
    for(int j=1;j!=NoC;j++){
	cout << setw(8) << j;
    }
    cout << endl;

	for(int j=1;j!=NoC;j++){
	    cout << "\e[38;5;238m" << setw(2) << j << "\e[0m";
	    for(int k=1;k!=NoC;k++){
		cout << setw(8) << clap_stat[0][j][k];
	    }
	    cout << endl;
	}
	
    cout << "-------- coincidences between claster pairs statistics (MSU) --------" << endl;
    cout << "\e[38;5;238m" << setw(2) << "M";
    for(int j=1;j!=NoC;j++){
	cout << setw(8) << j;
    }
    cout << endl;

	for(int j=1;j!=NoC;j++){
	    cout << "\e[38;5;238m" << setw(2) << j << "\e[0m";
	    for(int k=1;k!=NoC;k++){
		cout << setw(8) << clap_stat[1][j][k];
	    }
	    cout << endl;
	}
    cout << endl;
	
	
    cout << "clearing thread configs vector" << endl;
    int ptci = 0;
    cout << "Size " << ptc.size() << endl;
    while(!ptc.empty()){
	cout << "tfunc " << ptc[0]->tno << endl;
	cout << (long long)ptc[0] << endl;
	cout << "delete index " << ptci << endl;
	delete ptc[0];
	cout << "erase begin element " << endl;
	ptc.erase(ptc.begin());
	ptci++;
    }
    //ptc.clear();
    //delete ptconf;
    
    cout << "deleting buffers" << endl;

    ofs3.close();
    ofs4.close();

    delete [] fifo2;
    //for(int i=0;i<=NT;i++){
    //    delete ptc[i]; 
    //}
    //delete [] ptc;
    cout << "Done!" << endl;
    return 0;
}
