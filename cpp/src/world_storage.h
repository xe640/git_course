#ifndef WORLD_STORAGE
#define WORLD_STORAGE

#include "scene_types.h"
#include <list>

class WorldStorage{
private:
    static world_node* worldTree;
    static void add_to_node(world_node* node, world_element element);
public:
    static void addElement(world_element element);
    static void removeElement(int id);
    static const world_node& getWorldTree();
    static save_state* getSaveState();
    static void loadFromSaveState(save_state* toLoad);
};

#endif