cmake_minimum_required(VERSION 3.12)
project(FixMarketDataSystem)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find Packages
find_package(quickfix REQUIRED)
find_package(Boost REQUIRED COMPONENTS system thread)

# Include Directories
include_directories(${Boost_INCLUDE_DIRS})

# MarketDataSimulator
add_executable(MarketDataSimulator MarketDataSimulator/market_data_simulator.cpp)
target_link_libraries(MarketDataSimulator PRIVATE quickfix::quickfix)

# MarketDataClient
add_executable(MarketDataClient 
    MarketDataClient/main.cpp 
    MarketDataClient/FIXMarketDataApp.h 
    MarketDataClient/OHLCBarAggregator.h
)
target_link_libraries(MarketDataClient PRIVATE 
    quickfix::quickfix 
    Boost::system 
    Boost::thread
)

# Copy config files to output directory
if(WIN32)
    add_custom_command(TARGET MarketDataSimulator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/MarketDataSimulator/server.cfg"
        "$<TARGET_FILE_DIR:MarketDataSimulator>/server.cfg")
    
    add_custom_command(TARGET MarketDataClient POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/MarketDataClient/client.cfg"
        "$<TARGET_FILE_DIR:MarketDataClient>/client.cfg")
endif()
