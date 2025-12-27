#include <stdio.h>
#include <stdint.h>
#include "cxlEC.h"
#include <set>
#include <string.h>

#define PAGESIZE 4*1024

void format_with_commas(char *output, int64_t value) {
    char temp[30];
    sprintf(temp, "%ld", value);

    int len = strlen(temp);
    int comma_count = (len - 1) / 3;

    int output_index = 0;
    int temp_index = 0;

    for (int i = 0; i < len + comma_count; i++) {
        if ((len - temp_index) % 3 == 0 && temp_index > 0 && output_index < len + comma_count - 1) {
            output[output_index++] = ',';
        }
        output[output_index++] = temp[temp_index++];
    }
    output[output_index] = '\0';
}

int main() {
    uint64_t local_size = 4;
    uint64_t cxl_size = 10;
    uint64_t cxl_dev_num = 6;

    printf("------------------------ Setting ------------------------\n");

    CXL_EC_SYSTEM cxl_eco(local_size, cxl_size, cxl_dev_num, PAGESIZE); 

    FILE *file = fopen("/home/datalab/trace_generator/run_script/Trace/YCSB_4K.pout", "r");
    if (file == NULL) {
        printf("파일을 열 수 없습니다.\n");
        return 1;
    }

    fseek(file, 0, SEEK_END);
    double fileSize = ftell(file);
    fseek(file, 0, SEEK_SET);

    int Line = 1;
    char line[100];
    char formatted_line[30];

    printf("---------------------- Trace Start ----------------------\n");

    while (fgets(line, sizeof(line), file)) {

        format_with_commas(formatted_line, Line);
        if(line[0] == 'W'){ // Write
            char type = 'w';
            char *hexAddStr = strtok(line +1, " ");

            if(hexAddStr != NULL){
                uint32_t addr = strtoull(hexAddStr, nullptr, 16);
                cxl_eco.REQUEST(addr, type);
            }
        }
        else if(line[0] == 'R'){ // Read
            char type = 'r';
            char *hexAddStr = strtok(line +1, " ");

            if(hexAddStr != NULL){
                uint64_t addr = strtoull(hexAddStr, nullptr, 16);
                cxl_eco.REQUEST(addr, type);
            }
        }
        else if(line[0] == 'F'){ // Recovery
            char type = 'r';
            int failure_dev = atoi(line+2);

            cxl_eco.RECOVERY(failure_dev);
        }
        Line +=1;
    }

    printf("<CPU Request>\n");

    format_with_commas(formatted_line, Local_Load);
    printf("- Local Load: %s\n",formatted_line);

    format_with_commas(formatted_line, Local_Store);
    printf("- Local Store: %s\n",formatted_line);

    format_with_commas(formatted_line, CXL_Load);
    printf("- CXL Load: %s\n",formatted_line);

    format_with_commas(formatted_line, CXL_Store);
    printf("- CXL Store: %s\n",formatted_line);

    printf("\n");
    printf("<Switch Cache>\n");
    format_with_commas(formatted_line, CG_Switch_Hit_Count);
    printf("- CG_Switch_Hit_Count: %s\n",formatted_line);

    format_with_commas(formatted_line, CG_Switch_Miss_Count);
    printf("- CG_Switch_Miss_Count: %s\n",formatted_line);
    printf("- Hit Ratio: %.2f%%\n",(double)CG_Switch_Hit_Count/((double)CG_Switch_Hit_Count+(double)CG_Switch_Miss_Count)*(double)100);

    printf("\n");
    printf("<Memory Usage>\n");
    vector<uint64_t> mem = cxl_eco.MemUsed();
    printf("Local: %.2fGB\n",(double)mem[0]*PAGESIZE/1024/1024/1024);
    for(int i=1;i<7;i++){
        printf("CXL #%d: %.2fGB\n",i-1,(double)mem[i]*PAGESIZE/1024/1024/1024);
    }

    printf("---------------------- Trace Finish ----------------------\n");

    fclose(file);

    return 0;
}
