#ifndef CXL_EC_H
#define CXL_EC_H

#include <cstdlib>
#include <cstdint>
#include <list>
#include <any>
#include <vector>
#include <unordered_map>
#include <queue>
#include <bits/stdc++.h>
#include <algorithm>
#include <iostream>
#include "cache.h"

#define DATA 3
#define PARITY 1
#define MOD 7

using namespace std;

extern uint64_t Local_Load;
extern uint64_t Local_Store;
extern uint64_t CXL_Load;
extern uint64_t CXL_Store;
extern uint64_t Migrate;
extern uint64_t Recovered_Data;
extern uint64_t CG_Switch_Hit_Count;
extern uint64_t CG_Switch_Miss_Count;
extern uint64_t Global_Time;
extern vector<uint64_t> Current_CG;
extern unordered_set<uint64_t> store_frames;

class PAGE{
    public:
    int Data[4];
    bool allocation;
    uint64_t last_access;

    PAGE(){
        for(int i=0; i<4; ++i){
            Data[i] = 0;
        }
        allocation = 0;
        last_access = 0;
    }

    void setDATA(int* data, int option){
        if (option == 0){
            for(int i=0; i<4; ++i){
                this->Data[i] = 0;
            }
        }
        else{
            for(int i=0; i<4; ++i){
                this->Data[i] = data[i];
            }    
        }
    }

    void updateDATA(uint64_t data, uint64_t section){
        this->Data[section] = data;
    }

    int* getData(){
        return Data;
    }

    void alloc(bool alloc){
        allocation = alloc;
    }
    
    bool get_alloc(){
        return allocation;
    }

    void access(unsigned long long current_time){
        last_access = current_time;
    }

    uint64_t get_last_access(){
        return last_access;
    }
};


class CXL_EC_SYSTEM{
    private:
        int _pageSize;
        uint64_t _Local_size;
        uint32_t _CXL_mem_num;
        uint64_t _CXL_mem_size;
        uint64_t Local_End_Frame;
        uint64_t Each_CXL_Frame;
        uint64_t Total_Frame;

        deque<uint64_t> LOCAL_DRAM_Free; // Local Dram remaining memory 
        deque<uint64_t>* CXL_DEVS_free; // CXL Devices remaining memory

        PAGE* Frame;
        Cache* cache;
        unordered_map<uint64_t, uint64_t> vpn_to_pfn;
        unordered_map<uint64_t, uint64_t> pfn_to_vpn;
        map<uint64_t, array<uint64_t, DATA + PARITY - 1>> CG;

        
    public:
        CXL_EC_SYSTEM(uint64_t Local_size, uint64_t CXL_size, uint32_t CXL_num, int pageSize);
        ~CXL_EC_SYSTEM();

        // CPU request
        void REQUEST(uint64_t addr, char type);
        void WRITE(uint64_t PFN, uint64_t section);
        void READ(uint64_t PFN, uint64_t section);
        void RECOVERY(uint64_t Failure_Dev);
        uint64_t CXL_MEM_Alloc(uint64_t alloc_dev);
        uint64_t VPN2PFN(uint64_t VPN);

        // Cache
        void putToCache(uint64_t tag, uint64_t data);
        uint64_t getFromCache(uint64_t tag);

        // Decode
        // unique_ptr<int[]> DECODE(shared_ptr<CodingGroup> group, uint64_t crash_frame);
        vector<vector<int>> multiplyMatrices(const vector<vector<int>>& A, const vector<vector<int>>& B);
        int modInverse(int a, int mod);
        vector<vector<int>> invertMatrix(const vector<vector<int>>& mat);
        void printMatrix(const vector<vector<int>>& mat);

        // Encode
        unique_ptr<int[]> ENCODE(vector<uint64_t> victim_PFNs);
        void CALCULATE_PARITY(vector<vector<int>>& Original_Data, int* Parity);

        // Etc
        vector<uint64_t> MemUsed();
};

#endif
