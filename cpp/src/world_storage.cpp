#include "world_storage.h"

world_node* WorldStorage::worldTree = nullptr;


void WorldStorage::add_to_node(world_node* node, world_element element){
    node->insert(element);
}

void WorldStorage::addElement(world_element element){
    if(worldTree = nullptr){
        worldTree = new world_node();
    }

    add_to_node(worldTree, element);
}

const world_node& WorldStorage::getWorldTree(){
    if(worldTree = nullptr){
        worldTree = new world_node();
    }
    
    return *worldTree;
}