# TPC-H Query 5 (C++ Multithreaded)

C++ implementation of TPC-H Query 5 supporting single-threaded and multi-threaded execution.

## Requirements

* CMake >= 3.10
* C++11 compiler (GCC/Clang)
* TPC-H `dbgen` (generated at Scale Factor 2)

## Build

```bash
git clone <repository-url>
cd tpch-query5
mkdir build && cd build
cmake ..
make

```

## Usage

**Single-threaded:**

```bash
./tpch_query5 --r_name ASIA --start_date 1994-01-01 --end_date 1995-01-01 --threads 1 --table_path /path/to/tables --result_path /path/to/results

```

**Multi-threaded (4 threads):**

```bash
./tpch_query5 --r_name ASIA --start_date 1994-01-01 --end_date 1995-01-01 --threads 4 --table_path /path/to/tables --result_path /path/to/results

```

## Query Logic

Calculates total revenue (`sum(l_extendedprice * (1 - l_discount))`) per nation in the `ASIA` region for orders placed in `1994`, sorted in descending order of revenue.
