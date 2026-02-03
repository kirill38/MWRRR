struct thread_conf{
    unsigned tno; // thread index
    string iface_name;
    int *sck;
    queue<strplus> *p_fifo2;
    unsigned int *clano;
    thread_conf(int ind);
    ~thread_conf();
    atomic<bool> t_stop_signal;
    int pversion;
    int tfunc;
    bool end = false;
    __u8 src; //data source 0 = WR, 1 = MSU
    queue<__u8[25]> *msupqA;
    queue<__u8[25]> *msupqB;
    queue<__u8[25]> *msupqC;

    queue<__u8[25]> *wr2pqA;
    queue<__u8[25]> *wr2pqB;
    queue<__u8[25]> *wr2pqC;

    queue<__u8[13]> *wr3pqA;
    queue<__u8[13]> *wr3pqB;
    queue<__u8[13]> *wr3pqC;
    void swap();
};
thread_conf::thread_conf(int ind){
    tno = ind;
}
void thread_conf::swap(){
    switch(pversion){
	case 0:
	break;
	case 4:
	    wr2pqC = wr2pqA;
	    wr2pqA = wr2pqB;
	    wr2pqB = wr2pqC;
	    wr3pqC = wr3pqA;
	    wr3pqA = wr3pqB;
	    wr3pqB = wr3pqC;
	break;
	case 1:
	    msupqC = msupqA;
	    msupqA = msupqB;
	    msupqB = msupqC;
	break;
	case 2:
	    wr2pqC = wr2pqA;
	    wr2pqA = wr2pqB;
	    wr2pqB = wr2pqC;
	break;
	case 3:
	    wr3pqC = wr3pqA;
	    wr3pqA = wr3pqB;
	    wr3pqB = wr3pqC;
	break;
	case 6:
	    wr3pqC = wr3pqA;
	    wr3pqA = wr3pqB;
	    wr3pqB = wr3pqC;
	break;
    }
}

thread_conf::~thread_conf(){
}
