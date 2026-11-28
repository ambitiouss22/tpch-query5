#include "query5.hpp"
#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <map>
#include <chrono>

int main(int argc, char* argv[]) {
    std::string r_name, start_date, end_date, table_path, result_path;
    int num_threads = 0;

    if (!parseArgs(argc, argv, r_name, start_date, end_date, num_threads, table_path, result_path)) {
        std::cerr << "Failed to parse command line arguments." << std::endl;
        return 1;
    }

    typedef std::chrono::steady_clock Clock;
    std::vector<Customer> customer_data;
    std::vector<Order> orders_data;
    std::vector<LineItem> lineitem_data;
    std::vector<Supplier> supplier_data;
    std::vector<Nation> nation_data;
    std::vector<Region> region_data;

    Clock::time_point t0 = Clock::now();

    if (!readTPCHData(table_path, customer_data, orders_data, lineitem_data, supplier_data, nation_data, region_data)) {
        std::cerr << "Failed to read TPCH data." << std::endl;
        return 1;
    }

    Clock::time_point t1 = Clock::now();
    std::map<std::string, double> results;

    if (!executeQuery5(r_name, start_date, end_date, num_threads, customer_data, orders_data, lineitem_data, supplier_data, nation_data, region_data, results)) {
        std::cerr << "Failed to execute TPCH Query 5." << std::endl;
        return 1;
    }

    Clock::time_point t2 = Clock::now();

    if (!outputResults(result_path, results)) {
        std::cerr << "Failed to output results." << std::endl;
        return 1;
    }

    std::cout << "Threads: " << num_threads << std::endl;
    std::cout << "Data loading time : " << std::chrono::duration<double>(t1 - t0).count() << " s" << std::endl;
    std::cout << "Query exec time   : " << std::chrono::duration<double>(t2 - t1).count() << " s" << std::endl;
    std::cout << "TPCH Query 5 implementation completed." << std::endl;
    return 0;
}
