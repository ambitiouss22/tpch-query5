#ifndef QUERY5_HPP
#define QUERY5_HPP

#include <string>
#include <vector>
#include <map>

// One small struct per table, holding ONLY the columns Query 5 needs.
// (Much less memory than vector<map<string,string>>: a lineitem row is 24 bytes.)
struct Customer { int custkey; int nationkey; };
struct Order    { int orderkey; int custkey; int orderdate; };   // orderdate as YYYYMMDD
struct LineItem { int orderkey; int suppkey; double extendedprice; double discount; };
struct Supplier { int suppkey; int nationkey; };
struct Nation   { int nationkey; std::string name; int regionkey; };
struct Region   { int regionkey; std::string name; };

// Function to parse command line arguments
bool parseArgs(int argc, char* argv[], std::string& r_name, std::string& start_date, std::string& end_date, int& num_threads, std::string& table_path, std::string& result_path);

// Function to read TPCH data from the specified paths
bool readTPCHData(const std::string& table_path,
                  std::vector<Customer>& customer_data,
                  std::vector<Order>& orders_data,
                  std::vector<LineItem>& lineitem_data,
                  std::vector<Supplier>& supplier_data,
                  std::vector<Nation>& nation_data,
                  std::vector<Region>& region_data);

// Function to execute TPCH Query 5 using multithreading
bool executeQuery5(const std::string& r_name, const std::string& start_date, const std::string& end_date, int num_threads,
                   const std::vector<Customer>& customer_data,
                   const std::vector<Order>& orders_data,
                   const std::vector<LineItem>& lineitem_data,
                   const std::vector<Supplier>& supplier_data,
                   const std::vector<Nation>& nation_data,
                   const std::vector<Region>& region_data,
                   std::map<std::string, double>& results);

// Function to output results to the specified path
bool outputResults(const std::string& result_path, const std::map<std::string, double>& results);

#endif // QUERY5_HPP
