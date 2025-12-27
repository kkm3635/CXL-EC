#include "cxlEC.h"
#include <fec.h> 
#include <tuple>
#include <list>
#include <vector>
#include <iostream>
#include <cstdlib>
#include <ctime>
#include <algorithm>
#include <bits/stdc++.h>
#include <memory>
#include <unordered_set>

uint64_t Local_Load = 0;
uint64_t Local_Store = 0;
uint64_t CXL_Load = 0;
uint64_t CXL_Store = 0;
uint64_t Migrate = 0;
uint64_t Recovered_Data = 0;
uint64_t CG_Switch_Hit_Count = 0;
uint64_t CG_Switch_Miss_Count = 0;
uint64_t Global_Time = 0;
vector<uint64_t> Current_CG;
unordered_set<uint64_t> store_frames;

int huge = 0;

CXL_EC_SYSTEM::CXL_EC_SYSTEM(uint64_t Local_size, uint64_t CXL_size, uint32_t CXL_num, int pageSize){
    _pageSize = pageSize;
    _Local_size = Local_size;
    _CXL_mem_size = CXL_size;
    _CXL_mem_num = CXL_num;

    Local_End_Frame = (_Local_size * 1024 * 1024 * 1024 / pageSize) - 1;
    Each_CXL_Frame = CXL_size * 1024 * 1024 * 1024 / pageSize;
    Total_Frame = Local_End_Frame + Each_CXL_Frame * CXL_num + 1;

    // Memory allocator - local DRAM
    for(int i=0;i<=Local_End_Frame;i++){
        LOCAL_DRAM_Free.push_back(i);
    }
    printf("LOCAL DRAM: %ldGB / CXL DRAM: %ld / CXL num: %d", _Local_size,_CXL_mem_size, _CXL_mem_num);
    printf("\n");

    // Memory allocator - CXL DRAM
    CXL_DEVS_free = new deque<uint64_t>[_CXL_mem_num];
    if(CXL_DEVS_free == nullptr){
        std::cerr << "Error: Failed to allocate memory for CXL Devs" << std::endl;
        exit(1);
    }
    for(int i=0; i<CXL_num; ++i){
        for(int j=0; j<Each_CXL_Frame; ++j){
            CXL_DEVS_free[i].push_back(Local_End_Frame + 1 + j + i * Each_CXL_Frame);
        }
        printf("CXL #%d Frame Range: %ld ~ %ld\n", i, CXL_DEVS_free[i].front(), CXL_DEVS_free[i].back());
    }

    // Frame 동적 할당
    Frame = new (std::nothrow) PAGE[Total_Frame];
    if(Frame == nullptr){
        std::cerr << "Error: Failed to allocate memory for Frame" << std::endl;
        exit(1);
    }

    // Cache 동적 할당
    cache = new Cache(256);
    if(cache == nullptr){
        std::cerr << "Error: Failed to allocate memory for Cache" << std::endl;
        exit(1);
    }

}

CXL_EC_SYSTEM::~CXL_EC_SYSTEM(){
    if(Frame != nullptr){
        delete[] Frame;
        Frame = nullptr;
    }

    for(int i=0; i< _CXL_mem_num; ++i){
        CXL_DEVS_free[i].clear();
    }

    if(CXL_DEVS_free != nullptr){
        delete[] CXL_DEVS_free;
        CXL_DEVS_free = nullptr;
    }

    if(cache != nullptr){
        delete cache;
        cache = nullptr;
    }
}

//////////////////////////////////////////// CPU Request ////////////////////////////////////////////
void CXL_EC_SYSTEM::REQUEST(uint64_t addr, char type){
    Global_Time++;

    if(Global_Time==600000000){
	Local_Load = 0;
	Local_Store = 0;
	CXL_Load = 0;
	CXL_Store = 0;
    }

    uint64_t pageSize = _pageSize;
    uint64_t OFFmask = (1ULL << 12) - 1; 
    uint64_t offset = addr & OFFmask; 
    uint64_t VPN = addr/pageSize;
    uint64_t section = offset / 1024;
    uint64_t PFN = VPN2PFN(VPN);

    if(PFN > Total_Frame || PFN < 0) return;
    
    if(PFN <= Local_End_Frame){  // Local
        if(type == 'r'){  
            READ(PFN, section);
            Frame[PFN].access(Global_Time);
        }
        else{  
            Local_Store ++;
            WRITE(PFN, section);
            Frame[PFN].access(Global_Time);
        }
    }
    else{ // CXL
        int Dev = (PFN - Local_End_Frame - 1) / Each_CXL_Frame;
        if(Dev < 0 || Dev >= _CXL_mem_num){
            printf("PFN: %ld\n",PFN);
            printf("Error: Invalid Dev %d\n",Dev);
            exit(1);
        }

        if(type == 'r'){ 
            READ(PFN, section);
            Frame[PFN].access(Global_Time);
        }
        else{
            CXL_Store ++;
            WRITE(PFN, section);
            Frame[PFN].access(Global_Time);
        }
    }
}

uint64_t CXL_EC_SYSTEM::VPN2PFN(uint64_t VPN){
    if(LOCAL_DRAM_Free.size() ==0 && CXL_DEVS_free[0].size() == 0 && CXL_DEVS_free[1].size() == 0 &&CXL_DEVS_free[2].size() == 0 &&CXL_DEVS_free[3].size() == 0 && CXL_DEVS_free[4].size() == 0 && CXL_DEVS_free[5].size() == 0){
        printf("No more memory in all device");
        return 1;
    }

    uint64_t vpn = VPN;
    uint64_t pfn;

    auto it = vpn_to_pfn.find(vpn);
    if(it == vpn_to_pfn.end()){ // vpn <-> pfn 매핑 X (i.e., page fault)

        if(LOCAL_DRAM_Free.size() != 0){ // local DRAM allocate
            pfn = CXL_MEM_Alloc(15);
            vpn_to_pfn[vpn] = pfn;
            pfn_to_vpn[pfn] = vpn;
        }
        else{ // cxl DRAM allocate
            if(Current_CG.size() == 0){ 
                // coding group 단위로 할당
                vector<pair<int, size_t>> size_info;
                for(int i =0;i<_CXL_mem_num;++i){
                    //printf("%ld\n",CXL_DEVS_free[i].size());
                    size_info.emplace_back(i, CXL_DEVS_free[i].size());
                }
                sort(size_info.begin(), size_info.end(), [](const auto& a, const auto& b) {return a.second > b.second;});

                for(int i=0; i<DATA+PARITY; ++i){
                    int alloc_cxl_dev = size_info[i].first;
                    int alloc_pfn = CXL_MEM_Alloc(alloc_cxl_dev);
                    Current_CG.push_back(alloc_pfn);
                }

                if(Current_CG.size() != DATA+PARITY){
                    printf("No Valid CG Allocate!\n");
                    return 1;
                }
                
                // coding group update
                int parity_frame = Current_CG[DATA+PARITY-1];

                for(int i=0;i<DATA;i++){
                    array<uint64_t,DATA> others;
                    int idx = 0;

                    for(int j=0;j<DATA;++j){
                        if(i != j){
                            others[idx++] = Current_CG[j];
                        }
                    }
                    others[DATA-PARITY] = parity_frame;

                    CG[Current_CG[i]] = others;
                }
                
                // parity frame 할당 제외
                Current_CG.pop_back();

                // data frame 할당
                pfn = Current_CG.back();
                Current_CG.pop_back();

                // vpn <-> pfn 매핑
                vpn_to_pfn[vpn] = pfn;
                pfn_to_vpn[pfn] = vpn;
            }
            else{
                // data frame 할당
                pfn = Current_CG.back();
                Current_CG.pop_back();

                // vpn <-> pfn 매핑
                vpn_to_pfn[vpn] = pfn;
                pfn_to_vpn[pfn] = vpn;
            }
        }
    }
    else{ 
        pfn = vpn_to_pfn[vpn];
    }
    
    return pfn;
}

uint64_t CXL_EC_SYSTEM::CXL_MEM_Alloc(uint64_t alloc_cxl_dev){ // Memory allocation
    uint64_t pfn;

    if(alloc_cxl_dev == 15){ // local DRAM allocate
        if(!LOCAL_DRAM_Free.empty()){
            pfn = LOCAL_DRAM_Free.front();
            LOCAL_DRAM_Free.pop_front();
            Frame[pfn].alloc(1);
        }
    }
    else{ // cxl DRAM allocate
        pfn = CXL_DEVS_free[alloc_cxl_dev].front();
        CXL_DEVS_free[alloc_cxl_dev].pop_front();
        Frame[pfn].alloc(1);
    }

    return pfn;
}

void CXL_EC_SYSTEM::WRITE(uint64_t PFN, uint64_t section){
    static mt19937 generator(static_cast<unsigned int>(time(0)));
    uniform_int_distribution<int> distribution(0, MOD-1);

    int* data = Frame[PFN].getData();

    if(PFN <= Local_End_Frame){ // local store
        if(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0){ // 비어있는 경우
            for(int i=0;i<4;++i){
                uint64_t random_data = distribution(generator);
                Frame[PFN].updateDATA(random_data, i);
            }
        }
        else{ // 비어있지 않은 경우
            uint64_t random_data = distribution(generator);
            Frame[PFN].updateDATA(random_data, section);
        }
    }
    else if(PFN > Local_End_Frame){ // cxl store
        store_frames.insert(PFN);

        if(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0 && PFN > Local_End_Frame){ // 비어있는 경우
            // cache update
            CG_Switch_Miss_Count++;
            auto coding_group = CG[PFN];
            putToCache(PFN,coding_group[2]);

            // data update
            for(int i=0;i<4;++i){
                uint64_t random_data = distribution(generator);
                Frame[PFN].updateDATA(random_data, i);
            }
            // parity update
            uint64_t parity_frame = coding_group[DATA-1];
            vector<uint64_t> data_frames;
    
            data_frames.push_back(PFN);
            for(int i=0;i<DATA-1;++i){
                data_frames.push_back(coding_group[i]);
            }
            sort(data_frames.begin(), data_frames.end());
    
            unique_ptr<int[]> Parity = ENCODE(data_frames);
            for(int i=0;i<4;++i){
                Frame[parity_frame].updateDATA(Parity[i],i);
            }
        }
        else{ // 비어있지 않은 경우

            // data update
            uint64_t random_data = distribution(generator);
            Frame[PFN].updateDATA(random_data, section);

            // coding group info cache check & parity update
            auto coding_group = CG[PFN];
            uint64_t parity_frame = getFromCache(PFN);
            if(parity_frame == 0){ //cache miss
                CG_Switch_Miss_Count++;
                putToCache(PFN, coding_group[DATA-1]);
                parity_frame = coding_group[DATA-1];
            }
            else{ // cache hit
                CG_Switch_Hit_Count++;
            }
    
            vector<uint64_t> data_frames;
            data_frames.push_back(PFN);
            for(int i=0;i<DATA-1;++i){
                data_frames.push_back(coding_group[i]);
            }
            sort(data_frames.begin(), data_frames.end());
    
            unique_ptr<int[]> Parity = ENCODE(data_frames);
            for(int i=0;i<4;++i){
                Frame[parity_frame].updateDATA(Parity[i],i);
            }
        }
    }
}

void CXL_EC_SYSTEM::READ(uint64_t PFN, uint64_t section) {
    static mt19937 generator(static_cast<unsigned int>(time(0)));
    uniform_int_distribution<int> distribution(0, MOD-1);

    int* data = Frame[PFN].getData();
    if(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0 && PFN <= Local_End_Frame){ // local store
        Local_Store++;
        for(int i=0;i<4;++i){
            uint64_t random_data = distribution(generator);
            Frame[PFN].updateDATA(random_data, i);
        }
    }
    else if(!(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0) && PFN <= Local_End_Frame){ // local load
        Local_Load++;
    }
    else if(data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 0 && PFN > Local_End_Frame){ // cxl store
        CXL_Store++;
        store_frames.insert(PFN);

        // cache update
        CG_Switch_Miss_Count++;
        auto coding_group = CG[PFN];
        putToCache(PFN,coding_group[2]);

        for(int i=0;i<4;++i){
            uint64_t random_data = distribution(generator);
            Frame[PFN].updateDATA(random_data, i);
        }
        // parity update
        uint64_t parity_frame = coding_group[DATA-1];
        vector<uint64_t> data_frames;

        data_frames.push_back(PFN);
        for(int i=0;i<DATA-1;++i){
            data_frames.push_back(coding_group[i]);
        }
        sort(data_frames.begin(), data_frames.end());

        unique_ptr<int[]> Parity = ENCODE(data_frames);
        for(int i=0;i<4;++i){
            Frame[parity_frame].updateDATA(Parity[i],i);
        }
    }
    else{ // cxl load
        CXL_Load++;
    }
}


void CXL_EC_SYSTEM::RECOVERY(uint64_t Failure_Dev){

    // for(uint64_t frame = failure_dev_start_frame; frame <= failure_dev_end_frame; ++frame){
    //     for(const auto& [group, frames] : table2){
    //         if(find(frames.begin(), frames.end(), frame) != frames.end()){

    //             // Parity recovery Case
    //             if(frame >= failure_dev_start_frame + Parity_Frame){

    //                 vector<uint64_t> Coding_Group = getCodingGroup(frame);
    //                 Coding_Group.pop_back();
    //                 unique_ptr<int[]> Parity = ENCODE(Coding_Group);
    //                 Coding_Group.push_back(frame);

    //                 for(int i=0; i<4; ++i){
    //                     Frame[frame].updateDATA(Parity[i],i);
    //                 }
    //             }
    //             else{ // Data recovery Case
    //                 unique_ptr<int[]> recover_data = DECODE(group, frame);
    //                 for(int i=0; i<4; ++i){
    //                     Frame[frame].updateDATA(recover_data[i],i);
    //                 }
    //             }
    //             Recovered_Data ++;
    //         }
    //     }
    // }
    // printf("---------- Finish Recover ----------\n");
}

//////////////////////////////////////////// Encode ////////////////////////////////////////////

void CXL_EC_SYSTEM::CALCULATE_PARITY(vector<vector<int>>& Original_Data, int* Parity){
    for(int i=0;i<DATA;i++){
        for(int j=0;j<4;j++){
            Parity[j]+=(i+1)*Original_Data[i][j];

            if(Parity[j] > MOD){
                Parity[j] = Parity[j] % MOD;
            }
        }   
    }
}

unique_ptr<int[]> CXL_EC_SYSTEM::ENCODE(vector<uint64_t> Coding_Group){
    unique_ptr<int[]> parity(new int[4]{0,0,0,0});
    vector<vector<int>> data_matrix(DATA, vector<int>(4));

    for(int i=0; i < DATA; ++i){ // Original data -> matrix
        uint64_t PFN = Coding_Group[i];
        int* data = Frame[PFN].getData();
        for(int j=0; j<4; ++j){
            data_matrix[i][j] = data[j];
        }
    }

    CALCULATE_PARITY(data_matrix, parity.get());

    return parity;
}

//////////////////////////////////////////// Cache  ////////////////////////////////////////////

void CXL_EC_SYSTEM::putToCache(uint64_t tag, uint64_t data){
    cache->put(tag, data);
}

uint64_t CXL_EC_SYSTEM::getFromCache(uint64_t tag){
    uint64_t* dataPtr = cache->get(tag);
    return (dataPtr != nullptr) ? *dataPtr : 0;
}

//////////////////////////////////////////// Decode ////////////////////////////////////////////

// Function to print matrix
void CXL_EC_SYSTEM::printMatrix(const vector<vector<int>>& mat) {
    for (const auto& row : mat) {
        for (int elem : row) {
            cout << elem << " ";
        }
        cout << endl;
    }
    printf("\n");
}

vector<vector<int>> CXL_EC_SYSTEM::multiplyMatrices(const vector<vector<int>>& A, const vector<vector<int>>& B) {
    int rows = A.size();
    int cols = B[0].size();
    int n = A[0].size();

    vector<vector<int>> result(n, vector<int>(cols, 0));
    for (int i = 0; i < rows; ++i) {
        for (int j = 0; j < cols; ++j) {
            for (int k = 0; k < n; ++k) {
                result[i][j] = (result[i][j] + A[i][k] * B[k][j]) % MOD;
            }
        }
    }
    return result;
}

int CXL_EC_SYSTEM::modInverse(int a, int mod) {
    for (int x = 1; x < mod; ++x) {
        if ((a * x) % mod == 1) {
            return x;
        }
    }
    return 1;
}

vector<vector<int>> CXL_EC_SYSTEM::invertMatrix(const vector<vector<int>>& mat) {
    int n = mat.size();
    vector<vector<int>> augmented(n, vector<int>(2 * n));

    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            augmented[i][j] = mat[i][j];
        }
        augmented[i][n + i] = 1;
    }

    for (int i = 0; i < n; ++i) {
        if (augmented[i][i] == 0) {
            for (int k = i + 1; k < n; ++k) {
                if (augmented[k][i] != 0) {
                    swap(augmented[i], augmented[k]);
                    break;
                }
            }
        }

        int inv = modInverse(augmented[i][i], MOD);
        for (int j = 0; j < 2 * n; ++j) {
            augmented[i][j] = (augmented[i][j] * inv) % MOD;
        }

        for (int k = 0; k < n; ++k) {
            if (k != i) {
                int factor = augmented[k][i];
                for (int j = 0; j < 2 * n; ++j) {
                    augmented[k][j] = (augmented[k][j] - factor * augmented[i][j]) % MOD;
                    if (augmented[k][j] < 0) augmented[k][j] += MOD;
                }
            }
        }
    }

    vector<vector<int>> inverse(n, vector<int>(n));
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            inverse[i][j] = augmented[i][n + j];
        }
    }

    return inverse;
}

//unique_ptr<int[]> CXL_EC_SYSTEM::DECODE(shared_ptr<CodingGroup> group, uint64_t crash_frame){
    // unique_ptr<int[]> recover_data(new int[4]{0,0,0,0});
    // vector<vector<int>> crash_matrix;
    // vector<vector<int>> original_matrix;
    // int count = 0;
    // int erase_line;

    // int* original_data = Frame[crash_frame].getData();

    // // original matrix
    // for(auto it : group->frames){
    //     int* data = Frame[it].getData();
    //     vector<int> row(data, data+4);
    //     original_matrix.push_back(row);
    // }

    // // crash matrix 
    // for(auto it : group->frames){
    //     if(it == crash_frame){
    //         erase_line = count;
    //         continue;
    //     }

    //     int* data = Frame[it].getData();
    //     vector<int> row(data, data+4);
    //     crash_matrix.push_back(row);
    //     count++;
    // }
    // // if(erase_line!=0){
    // //     printf("\n");
    // //     printf("<original matrix>\n");
    // //     printMatrix(original_matrix);    
    // // }

    // // if(erase_line!=0){
    // //     printf("<crash matrix>\n");
    // //     printMatrix(crash_matrix);
    // // }

    // // unit matrix -> inverse matrix
    // vector<vector<int>> unit_matrix = {
    //     {1, 0, 0},
    //     {0, 1, 0},
    //     {0, 0, 1},
    //     {1, 2, 3}
    // };
    // unit_matrix.erase(unit_matrix.begin() + erase_line);
    // vector<vector<int>> inverse_matrix = invertMatrix(unit_matrix);

    // // if(erase_line!=0){
    // //     printf("<inverse matrix>\n");
    // //     printMatrix(inverse_matrix);
    // // }

    // // recover data
    // vector<vector<int>> recover_matrix = multiplyMatrices(inverse_matrix, crash_matrix);

    // // if(erase_line != 0){
    // //     printf("<recover matrix>\n");
    // //     printMatrix(recover_matrix);
    // //     printf("\n");
    // // }
    
    // for(size_t i = 0; i<4; ++i){
    //     recover_data[i] = recover_matrix[erase_line][i];
    // }

    // for(size_t i=0;i<4;++i){
    //     if(recover_data[i] != original_data[i]){
    //         printf("Wrong Decode!! \n");
    //         abort();
    //     }
    // }

    //return recover_data;
//}

////////////////////////////////////////////// Etc //////////////////////////////////////////////
vector<uint64_t> CXL_EC_SYSTEM::MemUsed(){
    vector<uint64_t> mem_used;
    mem_used.push_back(Local_End_Frame +1 - LOCAL_DRAM_Free.size());
    for(int i=0;i<_CXL_mem_num;++i){
        mem_used.push_back(Each_CXL_Frame - CXL_DEVS_free[i].size());
    }

    return mem_used;
}
