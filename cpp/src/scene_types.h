#ifndef SCENE_TYPES_H
#define SCENE_TYPES_H

#include "../include/GLM/glm.hpp"
#include "../include/GLM/gtc/matrix_transform.hpp"
#include "../include/GLM/gtc/type_ptr.hpp"
#include <iostream>
#include <cstdint>

#define EPSILON_ELEMENT_UNION 1e-5f

#define PLANE_TYPE_SIZE_VEC4 3
struct plane {
    glm::vec3 position;
    float size;
    glm::vec3 normal;
    float coneSize;
    glm::vec4 colour;

    inline float diagonal() const {
        float area = size * size;
        return glm::sqrt(2.0f * area);
    }
};

inline float cosAPlusB(float cosA, float cosB){
    if (cosA + cosB < 0.0f) return -1.0f;   // A+B > pi
    float sinA, sinB;
    sinA = glm::sqrt(glm::max(0.0f, 1.0f - cosA * cosA));
    sinB = glm::sqrt(glm::max(0.0f, 1.0f - cosB * cosB));
    return cosA * cosB - sinA * sinB;
}

inline plane operator+(const plane& a, const plane& b){
    float areaA = a.size * a.size;
    float areaB = b.size * b.size;
    float total = areaA + areaB;
    float coneAreaA = glm::max(2.0f * glm::pi<float>() * (1.0f - a.coneSize), EPSILON_ELEMENT_UNION);
    float coneAreaB = glm::max(2.0f * glm::pi<float>() * (1.0f - b.coneSize), EPSILON_ELEMENT_UNION);

    glm::vec3 weightedNormal = a.normal * areaA * coneAreaA + b.normal * areaB * coneAreaB;
    float weightedLen = glm::length(weightedNormal);
    glm::vec3 midNormal = (weightedLen > 1e-8f) ? (weightedNormal / weightedLen) : a.normal;
    
    float cosExtentA = cosAPlusB(glm::dot(midNormal, a.normal), a.coneSize);
    float cosExtentB = cosAPlusB(glm::dot(midNormal, b.normal), b.coneSize);
    float coneSize = glm::clamp(cosExtentA + cosExtentB, -2.0f, 2.0f) * 0.5f; //average

    float areaInverse = 1.0f / glm::max(EPSILON_ELEMENT_UNION, total);

    return plane {
        (a.position * areaA + b.position * areaB) * areaInverse,
        glm::sqrt(total),
        midNormal,
        coneSize,
        (a.colour * areaA + b.colour * areaB) * areaInverse
    };
}

inline float wardCost(const plane& a, const plane& b) {
    float wa = a.size * a.size, wb = b.size * b.size;
    glm::vec3 d = a.position - b.position;
    return (wa * wb / glm::max(wa + wb, EPSILON_ELEMENT_UNION)) * glm::dot(d, d);
}

#define WORLD_ELEMENT_FLAG_LEAF_NODE 1
#define WORLD_ELEMENT_FLAG_RIGHT_CHILD 2
#define WORLD_ELEMENT_FLAG_EMPTY 4
#define WORLD_ELEMENT_HEIGHT_PENALTY 50.0f

struct world_element {
    glm::vec3 emission;
    glm::vec3 albedo;
    float radius;
    plane surface;
    uint16_t treeHeight;
    uint16_t flags = WORLD_ELEMENT_FLAG_EMPTY;

    inline float averageCoverage() const {
        float bound = glm::pi<float>() * radius * radius;
        float cover = (bound - surface.size * surface.size) / bound;
        return cover;
    }

    inline int leftChild() const {
        return -1;
    }

    inline int rightChild() const {
        return -(1 << treeHeight);
    }

    inline int parent() const {
        return (flags & WORLD_ELEMENT_FLAG_RIGHT_CHILD) ? (1 << (treeHeight + 1)) : 1;
    }

    inline int sibling() const {
        const int s = (1 << (treeHeight + 1)) - 1;
        return (flags & WORLD_ELEMENT_FLAG_RIGHT_CHILD) ? s : -s;
    }

    inline int size() const {
        return -(1 << (treeHeight + 1)) + 1;
    }

    inline void increaseHeight(){
        treeHeight++;
    }

    inline void removeChild(){
        treeHeight--;
    }

    inline bool isLeaf() const {
        return flags & WORLD_ELEMENT_FLAG_LEAF_NODE;
    }

    inline bool isEmpty() const {
        return flags & WORLD_ELEMENT_FLAG_EMPTY;
    }

    inline bool isRightChild() const {
        return flags & WORLD_ELEMENT_FLAG_RIGHT_CHILD;
    }

    inline float ESS() const {
        float r2 = radius * radius;
        return glm::pi<float>() * r2 * r2 * 0.5f * averageCoverage();
    }

    world_element(){
        emission = glm::vec3(0.0f);
        albedo = glm::vec3(0.0f);
        surface = {};
        radius = 0.0f;
        treeHeight = 0;
        flags = WORLD_ELEMENT_FLAG_EMPTY;
    }

    world_element(glm::vec3 emission, glm::vec3 albedo, plane surface){
        this->emission = emission;
        this->albedo = albedo;
        this->surface = surface;
        radius = surface.diagonal();
        treeHeight = 0;
    }

    world_element(glm::vec3 emission, glm::vec3 albedo, float radius, plane surface){
        this->emission = emission;
        this->albedo = albedo;
        this->surface = surface;
        this->radius = radius;
        treeHeight = 0;
    }

    world_element(glm::vec3 emission, glm::vec3 albedo, float radius, plane surface, uint16_t treeHeight, uint16_t flags){
        this->emission = emission;
        this->albedo = albedo;
        this->surface = surface;
        this->radius = radius;
        this->treeHeight = treeHeight;
        this->flags = flags;
    }
};


inline world_element operator+(const world_element& a, const world_element& b){
    assert(a.treeHeight == b.treeHeight && "Attempted to merge two elements with unequal heights");
    
    float areaA = a.surface.size * a.surface.size;
    float areaB = b.surface.size * b.surface.size;
    float total = areaA + areaB;
    float areaInverse = 1.0f / glm::max(EPSILON_ELEMENT_UNION, total);
    
    plane newSurface = a.surface + b.surface;
    float boundingRadius = glm::max(
        glm::max(
            glm::distance(a.surface.position, newSurface.position) + a.radius,
            glm::distance(b.surface.position, newSurface.position) + b.radius
        ),
        newSurface.diagonal()
    );

    return world_element{
        (a.emission * areaA + b.emission * areaB) * areaInverse,
        (a.albedo   * areaA + b.albedo   * areaB) * areaInverse,
        boundingRadius,
        newSurface,
        static_cast<uint16_t>(a.treeHeight + 1),
        0 //no flags set, as a newly created union of two nodes cannot be empty
    };
}

inline float mergeCost(const world_element& a, const world_element& b){
    float cost = wardCost(a.surface, b.surface);
    float heightcost = (a.treeHeight + b.treeHeight + 1); //add one, leaf nodes have height 0
    cost +=  heightcost * heightcost * WORLD_ELEMENT_HEIGHT_PENALTY;
    return cost;
}

struct AABB {
    glm::vec3 min;
    glm::vec3 max;
};

inline AABB operator+(const AABB& a, const AABB&  b) {
    return AABB{glm::min(a.min, b.min), glm::max(a.max, b.max)};
}

#define MAX_LEAF_NODE_ELEMENTS 512
#define TREE_NODE_COUNT (2 * MAX_LEAF_NODE_ELEMENTS - 1)

struct world_node
{
    world_element elements[TREE_NODE_COUNT];
    uint16_t num_nodes;
    int16_t root;
    

    uint16_t bestSibling(world_element element) const {
        uint16_t bestSibling = static_cast<uint16_t>(root);
        float bestCost = INFINITY;
        uint16_t bestCapacitySibling = static_cast<uint16_t>(root);
        float bestCapacityCost = INFINITY;
        bool hasCapacitySibling = false;
        int id = root;
        // Ward cost is non-negative, and this is the minimum height penalty for any descendant.
        const float minimumDescendantCost =
            (element.treeHeight + 1.0f) * (element.treeHeight + 1.0f) * WORLD_ELEMENT_HEIGHT_PENALTY;

        while (id > -1) {
            if (id >= TREE_NODE_COUNT) {
                std::cout << "bestSibling traversal reached out-of-range index " << id << std::endl;
                return bestSibling;
            }
            const world_element& node = elements[id];
            if (node.isEmpty()) {
                id += node.size();
                continue;
            }

            const float cost = mergeCost(node, element);
            if (cost < bestCost) {
                bestCost = cost;
                bestSibling = static_cast<uint16_t>(id);
            }
            if (node.isLeaf() && node.treeHeight > 0 && cost < bestCapacityCost) {
                bestCapacityCost = cost;
                bestCapacitySibling = static_cast<uint16_t>(id);
                hasCapacitySibling = true;
            }

            if (!node.isLeaf() &&
                (!hasCapacitySibling || minimumDescendantCost < bestCapacityCost)) {
                id += node.leftChild();
            } else {
                id += node.size();
            }
        }

        // Fill existing reserved leaf space before choosing an insertion that grows the root.
        return hasCapacitySibling ? bestCapacitySibling : bestSibling;
    }

    void initializeNewRoot(uint16_t newRoot) {
        elements[newRoot].treeHeight = elements[root].treeHeight + 1;
        elements[newRoot].flags = WORLD_ELEMENT_FLAG_RIGHT_CHILD;
    }

    void parentRefit(uint16_t parentRefitId){
        int refitID = parentRefitId;
        while (refitID <= root)
        {
            world_element parentToRefit = elements[refitID];
            elements[refitID] = elements[refitID + parentToRefit.leftChild()] + elements[refitID + parentToRefit.rightChild()];
            elements[refitID].flags |= parentToRefit.isRightChild()? WORLD_ELEMENT_FLAG_RIGHT_CHILD : 0;
            refitID = refitID + parentToRefit.parent();
        }
        return;
    }

    void insert(world_element element){
        if (num_nodes == 0) {
            element.flags |= WORLD_ELEMENT_FLAG_LEAF_NODE;
            element.flags |= WORLD_ELEMENT_FLAG_RIGHT_CHILD;
            element.flags &= ~WORLD_ELEMENT_FLAG_EMPTY;
            element.treeHeight = 1;
            elements[2] = element; //root with empty slots means less code paths
            root = 2;
            num_nodes++;
            return;
        } else if (num_nodes == TREE_NODE_COUNT)
        {
            std::cout << "Warning: attempted to add an element node to a full world node tree" << std::endl;
            return;
        }

        uint16_t bestSibID = bestSibling(element);
        world_element bestSib = elements[bestSibID];
        uint16_t parentRefitId = 0;

        if (bestSib.isLeaf() && bestSib.treeHeight > 0) { //best sibling has empty slots
            uint16_t newHeight = bestSib.treeHeight - 1;
            // move new element to right child
            // move best sibling to left child
            // set refit id
            element.flags |= WORLD_ELEMENT_FLAG_LEAF_NODE;
            element.flags |= WORLD_ELEMENT_FLAG_RIGHT_CHILD;
            element.flags &= ~WORLD_ELEMENT_FLAG_EMPTY;
            element.treeHeight = newHeight;
            elements[bestSibID + bestSib.rightChild()] = element;

            bestSibID = bestSibID + bestSib.leftChild();
            bestSib.treeHeight = newHeight;
            bestSib.flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD;
            elements[bestSibID] = bestSib;
            
            parentRefitId = bestSibID + bestSib.parent();
        } else if (bestSibID == root){
            element.flags |= WORLD_ELEMENT_FLAG_LEAF_NODE;
            element.flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD; //root is always right child, new element will be left child
            element.flags &= ~WORLD_ELEMENT_FLAG_EMPTY;
            element.treeHeight = elements[root].treeHeight;
            uint16_t newroot = root + elements[root].parent();
            if (newroot >= TREE_NODE_COUNT){
                std::cout << "Warning: root oob, code path bestsib = root" << std::endl;
                return; //oob safeguard, should find a way to query if this happened, as it means that a new world node needs to be created, implement later
            }
            initializeNewRoot(newroot);
            elements[root + elements[root].sibling()] = element;
            root = newroot;
            parentRefitId = root;
        } else { // otherwise reorganize tree to add new element

            uint16_t originStack[elements[root].treeHeight + 1];
            uint16_t targetStack[elements[root].treeHeight + 1];
            bool childSideStack[elements[root].treeHeight + 1];
            int stackPos = 0;

            int toMoveId = bestSibID + bestSib.sibling();
            bool isFull = true;
            while (isFull){
                if (toMoveId < 0 || toMoveId >= TREE_NODE_COUNT ||
                    stackPos >= elements[root].treeHeight + 1) {
                    std::cout << "Warning: sibling relocation exceeded tree bounds at index "
                              << toMoveId << std::endl;
                    return;
                }
                originStack[stackPos] = static_cast<uint16_t>(toMoveId);
                const int parentId = toMoveId + elements[toMoveId].parent();
                if (parentId < 0 || parentId >= TREE_NODE_COUNT) {
                    std::cout << "Warning: sibling relocation parent is out of bounds at index "
                              << parentId << std::endl;
                    return;
                }
                childSideStack[stackPos] = !elements[parentId].isRightChild(); // in case sibling is empty
                toMoveId = parentId + elements[parentId].sibling();
                if (toMoveId < 0 || toMoveId >= TREE_NODE_COUNT) {
                    std::cout << "Warning: sibling relocation target is out of bounds at index "
                              << toMoveId << std::endl;
                    return;
                }
                targetStack[stackPos] = toMoveId;
                if (elements[toMoveId].isEmpty()) {isFull = false;}
                stackPos++;
            }

            if (toMoveId > root){
                uint16_t newroot = root + elements[root].parent();
                if (newroot >= TREE_NODE_COUNT){
                    std::cout << "Warning: root oob, code path general insert" << std::endl;
                    return;
                }
                initializeNewRoot(newroot);
                root = newroot;
            }

            for (--stackPos; stackPos >= 0; stackPos--){
                int targetId = targetStack[stackPos];
                int originId = originStack[stackPos];
                if (targetId < 0 || targetId >= TREE_NODE_COUNT ||
                    originId < 0 || originId >= TREE_NODE_COUNT) {
                    std::cout << "Warning: sibling relocation copy exceeded tree bounds." << std::endl;
                    return;
                }
                int toplevel = targetId;
                int spacemoved = 0;
                int moveSize = abs(elements[originId].size());
                while (spacemoved < moveSize)
                {
                    if (targetId < 0 || targetId >= TREE_NODE_COUNT ||
                        originId < 0 || originId >= TREE_NODE_COUNT) {
                        std::cout << "Warning: sibling relocation subtree exceeded tree bounds." << std::endl;
                        return;
                    }
                    elements[targetId] = elements[originId];
                    elements[targetId].increaseHeight();
                    elements[originId].flags |= WORLD_ELEMENT_FLAG_EMPTY;
                    if (elements[targetId].isLeaf()){
                        targetId += elements[targetId].size();
                        spacemoved += abs(elements[originId].size());
                        originId += elements[originId].size();
                    } else {
                        targetId--;
                        originId--;
                        spacemoved++;
                    }
                }
                elements[toplevel].flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD;
                elements[toplevel].flags |= childSideStack[stackPos]? WORLD_ELEMENT_FLAG_RIGHT_CHILD : 0;
            }

            element.flags &= ~WORLD_ELEMENT_FLAG_EMPTY;
            element.flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD;
            element.flags |= !bestSib.isRightChild()? WORLD_ELEMENT_FLAG_RIGHT_CHILD : 0;
            element.flags |= WORLD_ELEMENT_FLAG_LEAF_NODE;
            elements[bestSibID + bestSib.sibling()] = element;
            parentRefitId = bestSibID + bestSib.parent();
        }

        //refit parents from refit id to root
        parentRefit(parentRefitId);
        
        num_nodes++;
        return;
    }

    void remove(int16_t id){
        if (id == -1 || !elements[id].isLeaf()){
            return;
        }
        elements[id].flags |= WORLD_ELEMENT_FLAG_EMPTY;

        int16_t parent = id + elements[id].parent();
        int16_t sibling = id + elements[id].sibling();
        bool childSide = elements[parent].isRightChild();
        elements[parent] = elements[sibling];
        elements[parent].increaseHeight();
        elements[parent].flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD;
        if (childSide) {elements[parent].flags |= WORLD_ELEMENT_FLAG_RIGHT_CHILD;}

        parentRefit(elements[parent].parent() + parent);
        return;
    }

    int16_t closest(glm::vec3 pos) const{
        if (num_nodes == 0) {
            return -1;
        }

        world_element current = elements[root];
        int32_t id = root;
        uint16_t depth = 0;

        float best = INFINITY;

        while (!current.isLeaf())
        {
            int16_t leftID = id + current.leftChild();
            int16_t rightID = id + current.rightChild();

            glm::vec3 deltaRight = elements[rightID].surface.position - pos;
            glm::vec3 deltaLeft = elements[leftID].surface.position - pos;

            float distR = glm::dot(deltaRight, deltaRight); //squared distance
            float distL = glm::dot(deltaLeft, deltaLeft); //squared distance

            id = distR < distL ? rightID : leftID;
            best = glm::min(distL, distR);

            current = elements[id];
            depth++;
        }

        uint16_t bestID = id;
        id = root;
        best = glm::sqrt(best); //squared distance to actual distance

        while(id > -1){
            const world_element& node = elements[id];
            if (node.isEmpty()) {id += node.size(); continue;}
            float dist = glm::dot(node.surface.position - pos, node.surface.position - pos);
            if (dist < (best + node.radius) * (best + node.radius)) { //check if node may contain better candidates
                if (node.isLeaf()) {
                    if (dist < best * best) {best = glm::sqrt(dist); bestID = id;}
                    id += node.size(); //skip empty space after leaf
                } else {
                    id += node.leftChild();
                }
            } else {
                id += node.size(); //prune subtree
            }
        }

        return bestID;
    }
/*
    std::vector<plane> getRenderListLod(uint8_t lod) const{

    }
*/
};

struct tlas_node{
    int16_t parent = -1; // -1 for null
    int16_t left = -1;
    int16_t right = -1;
    world_node* node = nullptr;
};

#endif