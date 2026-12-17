#include "net_worker.hpp"
#include <iostream>
int main(int argc,char **argv)
{
    try { return net::worker(argc,argv); }
    catch(const std::exception &error) { std::cerr<<"scrap-net: "<<error.what()<<"\n"; return 1; }
}
