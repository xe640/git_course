#ifndef SCENE_TYPES_TESTS_H
#define SCENE_TYPES_TESTS_H

#include "../scene_types.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>

#define WORLD_NODE_TEST_ELEMENT_COUNT 64

inline world_element worldNodeTestElement(std::size_t index) {
    const float i = static_cast<float>(index);
    plane surface = {
        glm::vec3(
            static_cast<float>(index % 8) * 3.0f + static_cast<float>(index / 8) * 0.17f,
            static_cast<float>((index * 7) % 11) * 1.3f,
            static_cast<float>(index % 5) * 2.1f + static_cast<float>(index / 5) * 0.11f
        ),
        0.2f + static_cast<float>(index % 5) * 0.15f,
        glm::vec3(0.0f, 1.0f, 0.0f),
        0.85f,
        glm::vec4(i / 64.0f, 0.5f, 1.0f - i / 64.0f, 1.0f)
    };
    return world_element(glm::vec3(i), glm::vec3(1.0f), surface);
}

inline world_node worldNodeTestsInit() {
    std::cout << "worldNodeTestsInit: creating node." << std::endl;
    world_node node{};
    for (std::size_t i = 0; i < WORLD_NODE_TEST_ELEMENT_COUNT; ++i) {
        const world_element element = worldNodeTestElement(i);
        if (i > 0) {
            std::cout << "worldNodeTestsInit: bestSibling(" << i << ") begin; root="
                      << node.root << "." << std::endl;
            const uint16_t bestSibling = node.bestSibling(element);
            if (bestSibling < TREE_NODE_COUNT) {
                std::cout << "worldNodeTestsInit: bestSibling(" << i << ") end; id="
                          << bestSibling << ", height=" << node.elements[bestSibling].treeHeight
                          << ", leaf=" << node.elements[bestSibling].isLeaf()
                          << ", right=" << node.elements[bestSibling].isRightChild() << "." << std::endl;
            } else {
                std::cout << "worldNodeTestsInit: bestSibling(" << i
                          << ") returned out-of-range id " << bestSibling << "." << std::endl;
            }
        }
        std::cout << "worldNodeTestsInit: insert(" << i << ") begin." << std::endl;
        node.insert(element);
        std::cout << "worldNodeTestsInit: insert(" << i << ") end; num_nodes="
                  << node.num_nodes << ", root=" << node.root << "." << std::endl;
    }
    std::cout << "worldNodeTestsInit: finished." << std::endl;
    return node;
}

inline bool worldNodeTestSamePosition(const glm::vec3& a, const glm::vec3& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

inline bool worldNodeTestIsReachable(const world_node& node, int id) {
    if (id < 0 || id > node.root) {
        return false;
    }

    while (id != node.root) {
        const int parent = id + node.elements[id].parent();
        if (parent <= id || parent > node.root || node.elements[parent].isEmpty()) {
            return false;
        }
        id = parent;
    }
    return !node.elements[node.root].isEmpty();
}

inline bool worldNodeTreeValidationTest(const world_node& node) {
    std::cout << "worldNodeTreeValidationTest: begin." << std::endl;
    if (node.num_nodes != WORLD_NODE_TEST_ELEMENT_COUNT || node.root < 0 || node.root >= TREE_NODE_COUNT) {
        std::cout << "World node tree validation failed: invalid node count or root (nodes="
                  << node.num_nodes << ", root=" << node.root << ")." << std::endl;
        return false;
    }

    bool found[WORLD_NODE_TEST_ELEMENT_COUNT] = {};
    std::size_t leafCount = 0;
    int id = node.root;
    std::size_t visitedCount = 0;
    while (id > -1) {
        if (id >= TREE_NODE_COUNT || ++visitedCount > TREE_NODE_COUNT) {
            std::cout << "World node tree validation failed: traversal exceeded tree bounds." << std::endl;
            return false;
        }
        const world_element& element = node.elements[id];
        if (element.isEmpty()) {
            id += element.size();
            continue;
        }

        if (element.isLeaf()) {
            ++leafCount;
            bool matchesInsertedElement = false;
            for (std::size_t i = 0; i < WORLD_NODE_TEST_ELEMENT_COUNT; ++i) {
                if (worldNodeTestSamePosition(element.surface.position, worldNodeTestElement(i).surface.position)) {
                    if (found[i]) {
                        std::cout << "World node tree validation failed: inserted element " << i
                                  << " appears more than once." << std::endl;
                        return false;
                    }
                    found[i] = true;
                    matchesInsertedElement = true;
                    break;
                }
            }
            if (!matchesInsertedElement) {
                std::cout << "World node tree validation failed: leaf at index " << id
                          << " does not match an inserted element." << std::endl;
                return false;
            }
            id += element.size();
        } else {
            const int leftChild = id + element.leftChild();
            const int rightChild = id + element.rightChild();
            if (leftChild < 0 || leftChild >= TREE_NODE_COUNT ||
                rightChild < 0 || rightChild >= TREE_NODE_COUNT) {
                std::cout << "World node tree validation failed: internal node at index " << id
                          << " has an out-of-range child." << std::endl;
                return false;
            }
            const world_element& left = node.elements[leftChild];
            const world_element& right = node.elements[rightChild];
            if (left.isEmpty() || right.isEmpty() || left.treeHeight != right.treeHeight ||
                element.treeHeight != left.treeHeight + 1) {
                std::cout << "World node tree validation failed: internal node at index " << id
                          << " has empty or height-mismatched children." << std::endl;
                return false;
            }
            if (left.isRightChild() || !right.isRightChild()) {
                std::cout << "World node tree validation failed: child-side flags are inconsistent at index "
                          << id << "." << std::endl;
                return false;
            }
            id = leftChild;
        }
    }

    if (leafCount != WORLD_NODE_TEST_ELEMENT_COUNT) {
        std::cout << "World node tree validation failed: expected " << WORLD_NODE_TEST_ELEMENT_COUNT
                  << " leaves, found " << leafCount << "." << std::endl;
        return false;
    }
    for (std::size_t i = 0; i < WORLD_NODE_TEST_ELEMENT_COUNT; ++i) {
        if (!found[i]) {
            std::cout << "World node tree validation failed: inserted element " << i
                      << " is missing from the tree." << std::endl;
            return false;
        }
    }
    std::cout << "World node tree validation passed (" << leafCount << " non-empty leaves)." << std::endl;
    std::cout << "worldNodeTreeValidationTest: end." << std::endl;
    return true;
}

inline uint16_t worldNodeBestSiblingBruteForce(const world_node& node, world_element element) {
    uint16_t bestSibling = static_cast<uint16_t>(node.root);
    float bestCost = INFINITY;
    uint16_t bestCapacitySibling = static_cast<uint16_t>(node.root);
    float bestCapacityCost = INFINITY;
    bool hasCapacitySibling = false;

    for (int id = 0; id <= node.root; ++id) {
        if (node.elements[id].isEmpty() || !worldNodeTestIsReachable(node, id)) {
            continue;
        }

        const float cost = mergeCost(node.elements[id], element);
        if (cost < bestCost) {
            bestCost = cost;
            bestSibling = static_cast<uint16_t>(id);
        }
        if (node.elements[id].isLeaf() && node.elements[id].treeHeight > 0 &&
            cost < bestCapacityCost) {
            bestCapacityCost = cost;
            bestCapacitySibling = static_cast<uint16_t>(id);
            hasCapacitySibling = true;
        }
    }

    return hasCapacitySibling ? bestCapacitySibling : bestSibling;
}

inline bool worldNodeBestSiblingTest(const world_node& node) {
    std::cout << "worldNodeBestSiblingTest: begin." << std::endl;
    for (std::size_t i = 0; i < 16; ++i) {
        const world_element candidate = worldNodeTestElement(WORLD_NODE_TEST_ELEMENT_COUNT + i);
        std::cout << "worldNodeBestSiblingTest: bestSibling(" << i << ") begin." << std::endl;
        const uint16_t actual = node.bestSibling(candidate);
        std::cout << "worldNodeBestSiblingTest: bestSibling(" << i << ") end; result="
                  << actual << "." << std::endl;
        const uint16_t expected = worldNodeBestSiblingBruteForce(node, candidate);
        if (actual >= TREE_NODE_COUNT || node.elements[actual].isEmpty() ||
            !worldNodeTestIsReachable(node, actual)) {
            std::cout << "World node bestSibling test failed on case " << i
                      << ": branch-and-bound returned invalid node " << actual << "." << std::endl;
            return false;
        }
        const bool actualHasCapacity =
            node.elements[actual].isLeaf() && node.elements[actual].treeHeight > 0;
        const bool expectedHasCapacity =
            node.elements[expected].isLeaf() && node.elements[expected].treeHeight > 0;
        if (actualHasCapacity != expectedHasCapacity) {
            std::cout << "World node bestSibling test failed on case " << i
                      << ": branch-and-bound did not match the brute-force capacity preference."
                      << std::endl;
            return false;
        }

        const float actualCost = mergeCost(node.elements[actual], candidate);
        const float expectedCost = mergeCost(node.elements[expected], candidate);
        if (std::fabs(actualCost - expectedCost) > 1e-4f) {
            std::cout << "World node bestSibling test failed on case " << i
                      << ": branch-and-bound returned " << actual
                      << " (cost " << actualCost
                      << "), brute force returned " << expected
                      << " (cost " << expectedCost << ")." << std::endl;
            return false;
        }
    }
    std::cout << "World node bestSibling test passed (16 cases)." << std::endl;
    std::cout << "worldNodeBestSiblingTest: end." << std::endl;
    return true;
}

inline int16_t worldNodeClosestBruteForce(const world_node& node, const glm::vec3& position) {
    int16_t closest = -1;
    float bestDistance = INFINITY;

    for (int id = 0; id <= node.root; ++id) {
        const world_element& element = node.elements[id];
        if (element.isEmpty() || !element.isLeaf() || !worldNodeTestIsReachable(node, id)) {
            continue;
        }
        const glm::vec3 delta = element.surface.position - position;
        const float distance = glm::dot(delta, delta);
        if (distance < bestDistance) {
            bestDistance = distance;
            closest = static_cast<int16_t>(id);
        }
    }
    return closest;
}

inline bool worldNodeClosestTest(const world_node& node) {
    std::cout << "worldNodeClosestTest: begin." << std::endl;
    for (std::size_t i = 0; i < 16; ++i) {
        glm::vec3 query;
        if (i < 8) {
            query = worldNodeTestElement(i * 7).surface.position +
                glm::vec3(0.13f + static_cast<float>(i) * 0.01f, -0.07f, 0.19f);
        } else {
            query = glm::vec3(
                (static_cast<float>(i) - 11.0f) * 15.0f,
                static_cast<float>(i % 3) * 20.0f - 10.0f,
                (static_cast<float>(i) - 12.0f) * 7.0f
            );
        }

        std::cout << "worldNodeClosestTest: closest(" << i << ") begin." << std::endl;
        const int16_t actual = node.closest(query);
        std::cout << "worldNodeClosestTest: closest(" << i << ") end; result="
                  << actual << "." << std::endl;
        const int16_t expected = worldNodeClosestBruteForce(node, query);
        if (actual != expected) {
            std::cout << "World node closest test failed on case " << i
                      << ": branch-and-bound returned " << actual
                      << ", brute force returned " << expected << "." << std::endl;
            return false;
        }
    }
    std::cout << "World node closest test passed (16 cases)." << std::endl;
    std::cout << "worldNodeClosestTest: end." << std::endl;
    return true;
}

inline bool worldNodeTests() {
    std::cout << "worldNodeTests: fixture creation begin." << std::endl;
    const world_node node = worldNodeTestsInit();
    std::cout << "worldNodeTests: fixture creation end." << std::endl;
    std::cout << "worldNodeTests: tree validation begin." << std::endl;
    const bool treeValidationPassed = worldNodeTreeValidationTest(node);
    std::cout << "worldNodeTests: tree validation end." << std::endl;
    std::cout << "worldNodeTests: bestSibling begin." << std::endl;
    const bool bestSiblingPassed = worldNodeBestSiblingTest(node);
    std::cout << "worldNodeTests: bestSibling end." << std::endl;
    std::cout << "worldNodeTests: closest begin." << std::endl;
    const bool closestPassed = worldNodeClosestTest(node);
    std::cout << "worldNodeTests: closest end." << std::endl;
    return treeValidationPassed && bestSiblingPassed && closestPassed;
}

#endif
