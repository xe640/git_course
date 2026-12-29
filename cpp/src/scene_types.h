#ifndef SCENE_TYPES_H
#define SCENE_TYPES_H

#include "../include/GLM/glm.hpp"
#include "../include/GLM/gtc/matrix_transform.hpp"
#include "../include/GLM/gtc/type_ptr.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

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

#define MAX_LEAF_NODE_ELEMENTS 8192
#define TREE_NODE_COUNT (2 * MAX_LEAF_NODE_ELEMENTS - 1)

struct save_state;

struct world_node
{
    world_element elements[TREE_NODE_COUNT];
    uint16_t num_nodes = 0;
    int16_t root = -1;

    world_node() = default;
    explicit world_node(const save_state& state);
    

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
            assert(id < TREE_NODE_COUNT && "bestSibling traversal index is out of bounds");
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
            num_nodes = 1;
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
                return;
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
                assert(toMoveId >= 0 && toMoveId < TREE_NODE_COUNT &&
                    stackPos < elements[root].treeHeight + 1 &&
                    "sibling relocation exceeded tree bounds");
                originStack[stackPos] = static_cast<uint16_t>(toMoveId);
                const int parentId = toMoveId + elements[toMoveId].parent();
                assert(parentId >= 0 && parentId < TREE_NODE_COUNT &&
                    "sibling relocation parent is out of bounds");
                childSideStack[stackPos] = !elements[parentId].isRightChild(); // in case sibling is empty
                toMoveId = parentId + elements[parentId].sibling();
                assert(toMoveId >= 0 && toMoveId < TREE_NODE_COUNT &&
                    "sibling relocation target is out of bounds");
                targetStack[stackPos] = toMoveId;
                if (elements[toMoveId].isEmpty()) {isFull = false;}
                stackPos++;
            }

            if (toMoveId > root){
                uint16_t newroot = root + elements[root].parent();
                if (newroot >= TREE_NODE_COUNT){
                    return;
                }
                initializeNewRoot(newroot);
                root = newroot;
            }

            for (--stackPos; stackPos >= 0; stackPos--){
                int targetId = targetStack[stackPos];
                int originId = originStack[stackPos];
                assert(targetId >= 0 && targetId < TREE_NODE_COUNT &&
                    originId >= 0 && originId < TREE_NODE_COUNT &&
                    "sibling relocation copy exceeded tree bounds");
                int toplevel = targetId;
                shiftSubtreeUp(originId, targetId);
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

        parentRefit(parentRefitId);
        
        num_nodes += 2;
        return;
    }

    void remove(int id){
        if (id == -1 || !elements[id].isLeaf() || id > root){
            return;
        }
        elements[id].flags |= WORLD_ELEMENT_FLAG_EMPTY;

        int16_t target = id + elements[id].parent();
        int16_t origin = id + elements[id].sibling();
        bool childSide = elements[target].isRightChild();
        shiftSubtreeUp(origin, target);
        elements[target].flags &= ~WORLD_ELEMENT_FLAG_RIGHT_CHILD;
        if (childSide) {elements[target].flags |= WORLD_ELEMENT_FLAG_RIGHT_CHILD;}
        
        if (id == root) {num_nodes = 0;} else {
            parentRefit(elements[target].parent() + target);
            num_nodes -= 2;
        }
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

    private:
    void shiftSubtreeUp(uint16_t originId, uint16_t targetId){
        struct relocation {
            uint16_t origin;
            uint16_t target;
            world_element element;
        };

        int spacemoved = 0;
        int moveSize = abs(elements[originId].size());
        relocation relocations[moveSize];
        int relocationCount = 0;
        while (spacemoved < moveSize)
        {
            assert(targetId >= 0 && targetId < TREE_NODE_COUNT &&
                originId >= 0 && originId < TREE_NODE_COUNT &&
                "sibling relocation subtree exceeded tree bounds");
            const int sourceSize = elements[originId].size();
            world_element moved = elements[originId];
            moved.increaseHeight();
            relocations[relocationCount] = {
                static_cast<uint16_t>(originId),
                static_cast<uint16_t>(targetId),
                moved
            };
            if (moved.isLeaf()){
                targetId += moved.size();
                spacemoved += abs(sourceSize);
                originId += sourceSize;
            } else {
                targetId--;
                originId--;
                spacemoved++;
            }
            relocationCount++;
        }

        for (int i = 0; i < relocationCount; i++) {
            elements[relocations[i].origin].flags |= WORLD_ELEMENT_FLAG_EMPTY;
        }
        for (int i = 0; i < relocationCount; i++) {
            elements[relocations[i].target] = relocations[i].element;
        }
    }
};

namespace world_node_blob {
    constexpr uint16_t VERSION = 1;
    constexpr std::size_t HEADER_SIZE = 14;
    constexpr std::size_t ELEMENT_SIZE = 80;

    inline void appendU16(std::vector<uint8_t>& output, uint16_t value) {
        output.push_back(static_cast<uint8_t>(value & 0xffu));
        output.push_back(static_cast<uint8_t>((value >> 8) & 0xffu));
    }

    inline void appendU32(std::vector<uint8_t>& output, uint32_t value) {
        for (unsigned int shift = 0; shift < 32; shift += 8) {
            output.push_back(static_cast<uint8_t>((value >> shift) & 0xffu));
        }
    }

    inline void appendFloat(std::vector<uint8_t>& output, float value) {
        static_assert(sizeof(float) == sizeof(uint32_t), "Blob format requires 32-bit floats");
        static_assert(std::numeric_limits<float>::is_iec559, "Blob format requires IEEE-754 floats");
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        appendU32(output, bits);
    }

    inline void requireBytes(std::size_t size, std::size_t offset, std::size_t needed) {
        if (offset > size || needed > size - offset) {
            throw std::runtime_error("Truncated world-node save blob");
        }
    }

    inline uint16_t readU16(const uint8_t* input, std::size_t size, std::size_t& offset) {
        requireBytes(size, offset, 2);
        const uint16_t value = static_cast<uint16_t>(input[offset]) |
            (static_cast<uint16_t>(input[offset + 1]) << 8);
        offset += 2;
        return value;
    }

    inline uint32_t readU32(const uint8_t* input, std::size_t size, std::size_t& offset) {
        requireBytes(size, offset, 4);
        uint32_t value = 0;
        for (unsigned int shift = 0; shift < 32; shift += 8) {
            value |= static_cast<uint32_t>(input[offset++]) << shift;
        }
        return value;
    }

    inline float readFloat(const uint8_t* input, std::size_t size, std::size_t& offset) {
        const uint32_t bits = readU32(input, size, offset);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    inline glm::vec3 readVec3(const uint8_t* input, std::size_t size, std::size_t& offset) {
        const float x = readFloat(input, size, offset);
        const float y = readFloat(input, size, offset);
        const float z = readFloat(input, size, offset);
        return glm::vec3(x, y, z);
    }

    inline glm::vec4 readVec4(const uint8_t* input, std::size_t size, std::size_t& offset) {
        const float x = readFloat(input, size, offset);
        const float y = readFloat(input, size, offset);
        const float z = readFloat(input, size, offset);
        const float w = readFloat(input, size, offset);
        return glm::vec4(x, y, z, w);
    }

    inline void appendElement(std::vector<uint8_t>& output, const world_element& element) {
        appendFloat(output, element.emission.x);
        appendFloat(output, element.emission.y);
        appendFloat(output, element.emission.z);
        appendFloat(output, element.albedo.x);
        appendFloat(output, element.albedo.y);
        appendFloat(output, element.albedo.z);
        appendFloat(output, element.radius);
        appendFloat(output, element.surface.position.x);
        appendFloat(output, element.surface.position.y);
        appendFloat(output, element.surface.position.z);
        appendFloat(output, element.surface.size);
        appendFloat(output, element.surface.normal.x);
        appendFloat(output, element.surface.normal.y);
        appendFloat(output, element.surface.normal.z);
        appendFloat(output, element.surface.coneSize);
        appendFloat(output, element.surface.colour.x);
        appendFloat(output, element.surface.colour.y);
        appendFloat(output, element.surface.colour.z);
        appendFloat(output, element.surface.colour.w);
        appendU16(output, element.treeHeight);
        appendU16(output, element.flags);
    }

    inline world_element readElement(const uint8_t* input, std::size_t size, std::size_t& offset) {
        const glm::vec3 emission = readVec3(input, size, offset);
        const glm::vec3 albedo = readVec3(input, size, offset);
        const float radius = readFloat(input, size, offset);
        plane surface = {
            readVec3(input, size, offset),
            readFloat(input, size, offset),
            readVec3(input, size, offset),
            readFloat(input, size, offset),
            readVec4(input, size, offset)
        };
        const uint16_t treeHeight = readU16(input, size, offset);
        const uint16_t flags = readU16(input, size, offset);
        return world_element(emission, albedo, radius, surface, treeHeight, flags);
    }
}

struct save_state {
    std::vector<world_element> world_data;
    uint16_t num_nodes = 0;
    int16_t root = -1;

    save_state() = default;

    explicit save_state(const world_node& node) : num_nodes(node.num_nodes) {
        if (node.num_nodes == 0) {
            return;
        }
        if (node.root < 0 || node.root >= TREE_NODE_COUNT ||
            node.num_nodes > TREE_NODE_COUNT) {
            throw std::invalid_argument("Cannot save a world node with invalid root/count");
        }

        root = node.root;
        world_data.assign(node.elements, node.elements + root + 1);
    }

    void validate() const {
        if (num_nodes == 0) {
            if (root != -1 || !world_data.empty()) {
                throw std::invalid_argument("Empty save state has inconsistent metadata");
            }
            return;
        }
        if (num_nodes > TREE_NODE_COUNT || root < 0 || root >= TREE_NODE_COUNT ||
            world_data.size() != static_cast<std::size_t>(root) + 1) {
            throw std::invalid_argument("World-node save state has inconsistent root/count/data");
        }
    }

    std::vector<uint8_t> serialize() const {
        validate();
        std::vector<uint8_t> blob;
        blob.reserve(world_node_blob::HEADER_SIZE +
            world_data.size() * world_node_blob::ELEMENT_SIZE);
        blob.push_back('W');
        blob.push_back('N');
        blob.push_back('D');
        blob.push_back('1');
        world_node_blob::appendU16(blob, world_node_blob::VERSION);
        world_node_blob::appendU32(blob, static_cast<uint32_t>(world_data.size()));
        world_node_blob::appendU16(blob, num_nodes);
        world_node_blob::appendU16(blob, static_cast<uint16_t>(root));
        for (const world_element& element : world_data) {
            world_node_blob::appendElement(blob, element);
        }
        return blob;
    }

    static save_state deserialize(const uint8_t* blob, std::size_t blobSize) {
        if (blob == nullptr || blobSize < world_node_blob::HEADER_SIZE) {
            throw std::runtime_error("Invalid or truncated world-node save blob");
        }
        if (blob[0] != 'W' || blob[1] != 'N' || blob[2] != 'D' || blob[3] != '1') {
            throw std::runtime_error("World-node save blob has invalid magic");
        }

        std::size_t offset = 4;
        const uint16_t version = world_node_blob::readU16(blob, blobSize, offset);
        if (version != world_node_blob::VERSION) {
            throw std::runtime_error("Unsupported world-node save blob version");
        }
        const uint32_t elementCount = world_node_blob::readU32(blob, blobSize, offset);
        if (elementCount > TREE_NODE_COUNT) {
            throw std::runtime_error("World-node save blob element count exceeds capacity");
        }

        save_state state;
        state.num_nodes = world_node_blob::readU16(blob, blobSize, offset);
        const uint16_t serializedRoot = world_node_blob::readU16(blob, blobSize, offset);
        state.root = serializedRoot == std::numeric_limits<uint16_t>::max()
            ? -1
            : static_cast<int16_t>(serializedRoot);
        const std::size_t expectedSize = world_node_blob::HEADER_SIZE +
            static_cast<std::size_t>(elementCount) * world_node_blob::ELEMENT_SIZE;
        if (blobSize != expectedSize) {
            throw std::runtime_error("World-node save blob has invalid size");
        }

        state.world_data.reserve(elementCount);
        for (uint32_t i = 0; i < elementCount; ++i) {
            state.world_data.push_back(world_node_blob::readElement(blob, blobSize, offset));
        }
        state.validate();
        return state;
    }

    static save_state deserialize(const std::vector<uint8_t>& blob) {
        return deserialize(blob.data(), blob.size());
    }
};

inline world_node::world_node(const save_state& state) {
    state.validate();
    num_nodes = state.num_nodes;
    root = state.root;
    std::copy(state.world_data.begin(), state.world_data.end(), elements);
}

#endif