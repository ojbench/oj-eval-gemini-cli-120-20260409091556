#pragma once

#include "Task.hpp"
#include <vector>

class TaskNode {
    friend class TimingWheel;
    friend class Timer;
public:
    TaskNode(Task* task) : task(task), next(nullptr), prev(nullptr), time(0) {}

    void* operator new(size_t size) {
        if (!free_list) {
            size_t chunk_size = 1024 * 1024;
            TaskNode* chunk = (TaskNode*)::operator new(chunk_size * sizeof(TaskNode));
            chunks.push_back(chunk);
            for (size_t i = 0; i < chunk_size; ++i) {
                chunk[i].next = free_list;
                free_list = &chunk[i];
            }
        }
        TaskNode* node = free_list;
        free_list = free_list->next;
        return node;
    }

    void operator delete(void* ptr) {
        if (!ptr) return;
        TaskNode* node = static_cast<TaskNode*>(ptr);
        node->next = free_list;
        free_list = node;
    }

private:
    Task* task;
    TaskNode* next, *prev;
    size_t time;

    inline static TaskNode* free_list = nullptr;
    inline static std::vector<TaskNode*> chunks;
};

class TimingWheel {
    friend class Timer;
public:
    TimingWheel(size_t size, size_t interval) : size(size), interval(interval), current_slot(0) {
        slots = new TaskNode*[size];
        for (size_t i = 0; i < size; ++i) {
            slots[i] = new TaskNode(nullptr);
            slots[i]->next = slots[i];
            slots[i]->prev = slots[i];
        }
    }
    ~TimingWheel() {
        for (size_t i = 0; i < size; ++i) {
            TaskNode* curr = slots[i]->next;
            while (curr != slots[i]) {
                TaskNode* next = curr->next;
                delete curr;
                curr = next;
            }
            delete slots[i];
        }
        delete[] slots;
    }
    
    void push_back(size_t slot, TaskNode* node) {
        TaskNode* head = slots[slot];
        node->prev = head->prev;
        node->next = head;
        head->prev->next = node;
        head->prev = node;
    }
    
    void remove(TaskNode* node) {
        if (node->prev && node->next) {
            node->prev->next = node->next;
            node->next->prev = node->prev;
            node->prev = nullptr;
            node->next = nullptr;
        }
    }

private:
    const size_t size, interval;
    size_t current_slot;
    TaskNode** slots;
};

class Timer {
public:    
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
    Timer(Timer&&) = delete;
    Timer& operator=(Timer&&) = delete;

    Timer() : sec_wheel(60, 1), min_wheel(60, 60), hour_wheel(24, 3600) {}
    ~Timer() {}

    TaskNode* addTask(Task* task) {
        TaskNode* node = new TaskNode(task);
        node->time = task->getFirstInterval();
        if (!insertTaskNode(node)) {
            delete node;
            return nullptr;
        }
        return node;
    }

    void cancelTask(TaskNode *p) {
        if (p) {
            if (p->prev && p->next) {
                p->prev->next = p->next;
                p->next->prev = p->prev;
            }
            delete p;
        }
    }

    std::vector<Task*> tick() {
        std::vector<Task*> triggered_tasks;

        sec_wheel.current_slot = (sec_wheel.current_slot + 1) % 60;
        bool min_advanced = (sec_wheel.current_slot == 0);
        bool hour_advanced = false;

        if (min_advanced) {
            min_wheel.current_slot = (min_wheel.current_slot + 1) % 60;
            hour_advanced = (min_wheel.current_slot == 0);
        }

        if (hour_advanced) {
            hour_wheel.current_slot = (hour_wheel.current_slot + 1) % 24;
            TaskNode* curr = hour_wheel.slots[hour_wheel.current_slot]->next;
            while (curr != hour_wheel.slots[hour_wheel.current_slot]) {
                TaskNode* next = curr->next;
                hour_wheel.remove(curr);
                
                curr->time %= 3600;
                size_t target = (min_wheel.current_slot + curr->time / 60) % 60;
                min_wheel.push_back(target, curr);
                
                curr = next;
            }
        }

        if (min_advanced) {
            TaskNode* curr = min_wheel.slots[min_wheel.current_slot]->next;
            while (curr != min_wheel.slots[min_wheel.current_slot]) {
                TaskNode* next = curr->next;
                min_wheel.remove(curr);
                
                curr->time %= 60;
                size_t target = (sec_wheel.current_slot + curr->time / 1) % 60;
                sec_wheel.push_back(target, curr);
                
                curr = next;
            }
        }

        TaskNode* curr = sec_wheel.slots[sec_wheel.current_slot]->next;
        while (curr != sec_wheel.slots[sec_wheel.current_slot]) {
            TaskNode* next = curr->next;
            sec_wheel.remove(curr);
            
            triggered_tasks.push_back(curr->task);
            
            size_t period = curr->task->getPeriod();
            if (period > 0) {
                curr->time = period;
                if (!insertTaskNode(curr)) {
                    delete curr;
                }
            } else {
                delete curr;
            }
            
            curr = next;
        }

        return triggered_tasks;
    }

private:
    TimingWheel sec_wheel;
    TimingWheel min_wheel;
    TimingWheel hour_wheel;

    bool insertTaskNode(TaskNode* node) {
        size_t time = node->time;
        if (time / 1 <= 60) {
            size_t target = (sec_wheel.current_slot + time / 1) % 60;
            sec_wheel.push_back(target, node);
            node->time = time;
            return true;
        } else {
            time = time + sec_wheel.current_slot * 1;
            if (time / 60 <= 60) {
                size_t target = (min_wheel.current_slot + time / 60) % 60;
                min_wheel.push_back(target, node);
                node->time = time;
                return true;
            } else {
                time = time + min_wheel.current_slot * 60;
                if (time / 3600 <= 24) {
                    size_t target = (hour_wheel.current_slot + time / 3600) % 24;
                    hour_wheel.push_back(target, node);
                    node->time = time;
                    return true;
                } else {
                    return false;
                }
            }
        }
    }
};