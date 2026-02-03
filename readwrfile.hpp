#include <iostream>
#include <fstream>
#include <string>

using namespace std;

extern mutex io_mtx_log;
extern mutex io_mtx_data;

// ---- WR file reader ----

int readwrfile(thread_conf* tc, queue<strplus>* &pbuf, atomic<bool>* ss){
	strplus stt;
	fstream f;
	string str_buf;
	string sver;
	char cver[20];
	char nver[4]={0};
	int v1,v2,v3;
	int ip1;
	int error_count=0;
//	bool stopsig = false;

	f.open(tc->iface_name, ios::in);
	if (!f.is_open()) {
	    {
		lock_guard<mutex> lock(io_mtx_log);
		printf("READWRFILE: file not exists.\n");
	    }
	    return 0;
	}
	
	//sleep(5);

	while (!ss->load()){
		
		if(!getline(f, str_buf)){
		    break;
		}
		sscanf(str_buf.c_str(), "V%d.%d.%d" , &v1, &v2, &v3);
		
		switch(v1){
		    case 2:
			sscanf(str_buf.c_str(), "V%*d.%*d#IP:%u.%*d.%*d.%d:%*d#Timestamp:%u.%u#Ctr:%u#Pol:%u#O'flow:%*d#FIFOFull:%*d#ChannelID:%u",
			&ip1, &stt.cl_ip, &stt.sec, &stt.nsec, &stt.cntr, &stt.pol, &stt.chid);
		    break;
		    case 3:
			sscanf(str_buf.c_str(), "V%*d.%*d.%*d#IP:%u.%*d.%*d.%d:%*d#Timestamp:%u.%u#Ctr:%u#Pol:%u#ChannelID:%u",
			&ip1, &stt.cl_ip, &stt.sec, &stt.nsec, &stt.cntr, &stt.pol, &stt.chid);
		    break;
		    default:
			{
			    lock_guard<mutex> lock(io_mtx_log);
			    printf("READWRFILE: unknown version (%s).\n", cver);
			}
		    break;
		}
		
		//printf("v=%d ip1=%d cl_ip=%d sec=%d nsec=%d cntr=%d pol=%d chid=%d\n", v1, ip1, stt.cl_ip, stt.sec, stt.nsec, stt.cntr, stt.pol, stt.chid);
		
		    {
			//lock_guard<recursive_mutex> lock(io_mtx_r);
			lock_guard<mutex> lock(io_mtx_data);
			//stopsig = ss->load();
			//lock_guard<mutex> lock(io_mtx);
			pbuf->push(stt);
		    }
	}
	f.close();
	tc->end = true;
	return 1;
}