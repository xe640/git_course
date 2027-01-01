#include "world_storage.h"

world_node* WorldStorage::worldTree = nullptr;


void WorldStorage::add_to_node(world_node* node, world_element element){
    node->insert(element);
}

void WorldStorage::addElement(world_element element){
    if (worldTree == nullptr){
        worldTree = new world_node();
    }

    add_to_node(worldTree, element);
}

void WorldStorage::removeElement(int id){
    if (worldTree == nullptr){
        worldTree = new world_node();
    }

    worldTree->remove(id);
}

const world_node& WorldStorage::getWorldTree(){
    if (worldTree == nullptr){
        worldTree = new world_node();
    }

    return *worldTree;
}

save_state* WorldStorage::getSaveState(){
    if (worldTree == nullptr){
        return nullptr;
    }
    return new save_state(*worldTree);
}

void WorldStorage::loadFromSaveState(save_state* data){
    if (data == nullptr) {return;}
    if (worldTree != nullptr){
        delete worldTree;
        worldTree = nullptr;
    }

    worldTree = new world_node(*data);
    delete data;
    data = nullptr;
}