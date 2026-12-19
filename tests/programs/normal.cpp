#include <iostream>
#include <thread>
#include <stdexcept>
#include <numeric>
int main(){ int total=0; std::thread t([&]{total=std::gcd(771,347);}); t.join();
try {throw std::invalid_argument("wrong");}
catch(const std::exception &e){std::cout << "Caught " << e.what() << " " << total << std::endl;}
}
