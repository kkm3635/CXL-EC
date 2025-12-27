#ifndef CACHE_H
#define CACHE_H

#include <list>
#include <unordered_map>
#include <cstdint>
#include <iostream>
#include "cxlEC.h"

using namespace std;


extern int huge;

class CacheEntry {
    public:
        uint64_t tag;
        uint64_t data;

        CacheEntry(uint64_t t, uint64_t d) : tag(t), data(d) {}
};

class Cache{
    private:
        int capacity;
        list<CacheEntry> cacheList;
        unordered_map<uint64_t, list<CacheEntry>::iterator> cacheMap;

	inline uint64_t normalizeTag(uint64_t tag){
		if(huge){
			return tag & ~((1ULL << (21-12)) -1);
		}
		else return tag;
	}

    public:
        Cache(int cap) : capacity(cap) {}

        void put(uint64_t tag, uint64_t data){
            uint64_t ntag = normalizeTag(tag);    
	
	    auto it = cacheMap.find(ntag);
            if(it != cacheMap.end()){ // cache hit
                it->second->data = data;
                cacheList.splice(cacheList.begin(), cacheList, it->second);
            }
            else{ // cache miss
                if(cacheList.size() >= static_cast<size_t>(capacity)){
                    auto lru = cacheList.back();
                    cacheMap.erase(lru.tag);
                    cacheList.pop_back();
                }

                // new entry insert
                cacheList.emplace_front(ntag,data);
                cacheMap[ntag] = cacheList.begin();
            }
        }

        uint64_t* get(uint64_t tag){
            uint64_t ntag = normalizeTag(tag);
	    auto it = cacheMap.find(ntag);
            if(it == cacheMap.end()) return nullptr; // cache에 없음
            // MRU update
            cacheList.splice(cacheList.begin(), cacheList, it->second);
            return &(cacheList.begin()->data);
        }
};

#endif
