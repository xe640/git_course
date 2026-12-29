#ifndef SCENE_TYPES_TESTS_H
#define SCENE_TYPES_TESTS_H

#include "../scene_types.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>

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

inline bool worldNodeCollectSubtreeLeafPositions(
    const world_node& node,
    int subtreeRoot,
    std::vector<glm::vec3>& positions
) {
    std::vector<int> pending;
    pending.push_back(subtreeRoot);
    bool visited[TREE_NODE_COUNT] = {};

    while (!pending.empty()) {
        const int id = pending.back();
        pending.pop_back();
        if (id < 0 || id >= TREE_NODE_COUNT || visited[id]) {
            return false;
        }
        visited[id] = true;

        const world_element& element = node.elements[id];
        if (element.isEmpty()) {
            return false;
        }
        if (element.isLeaf()) {
            positions.push_back(element.surface.position);
            continue;
        }

        const int leftChild = id + element.leftChild();
        const int rightChild = id + element.rightChild();
        if (leftChild < 0 || leftChild >= TREE_NODE_COUNT ||
            rightChild < 0 || rightChild >= TREE_NODE_COUNT) {
            return false;
        }
        pending.push_back(leftChild);
        pending.push_back(rightChild);
    }

    return true;
}

inline bool worldNodeNoOrphansTest(
    const world_node& node,
    std::size_t expectedLeafCount,
    std::size_t expectedNodeCount,
    std::size_t testCase
) {
    if (node.root < 0 || node.root >= TREE_NODE_COUNT) {
        std::cout << "Repeated subtree removal test failed on case " << testCase
                  << ": invalid root " << node.root << "." << std::endl;
        return false;
    }

    bool reachable[TREE_NODE_COUNT] = {};
    int parentOf[TREE_NODE_COUNT];
    for (int id = 0; id < TREE_NODE_COUNT; ++id) {
        parentOf[id] = -2;
    }
    std::vector<int> pending;
    pending.push_back(node.root);
    parentOf[node.root] = -1;
    std::size_t leafCount = 0;
    std::size_t nodeCount = 0;

    while (!pending.empty()) {
        const int id = pending.back();
        pending.pop_back();
        if (id < 0 || id >= TREE_NODE_COUNT || reachable[id]) {
            std::cout << "Repeated subtree removal test failed on case " << testCase
                      << ": invalid or multiply referenced node " << id << "." << std::endl;
            return false;
        }
        reachable[id] = true;

        const world_element& element = node.elements[id];
        if (element.isEmpty()) {
            std::cout << "Repeated subtree removal test failed on case " << testCase
                      << ": reachable node " << id << " is empty; parent=" << parentOf[id];
            if (parentOf[id] >= 0) {
                const world_element& parent = node.elements[parentOf[id]];
                std::cout << ", parent height=" << parent.treeHeight
                          << ", flags=" << parent.flags
                          << ", left=" << parentOf[id] + parent.leftChild()
                          << ", right=" << parentOf[id] + parent.rightChild();
            }
            std::cout << "." << std::endl;
            return false;
        }
        ++nodeCount;
        if (element.isLeaf()) {
            ++leafCount;
            continue;
        }

        const int leftChild = id + element.leftChild();
        const int rightChild = id + element.rightChild();
        if (leftChild < 0 || leftChild >= TREE_NODE_COUNT ||
            rightChild < 0 || rightChild >= TREE_NODE_COUNT) {
            std::cout << "Repeated subtree removal test failed on case " << testCase
                      << ": node " << id << " has an out-of-range child." << std::endl;
            return false;
        }
        parentOf[leftChild] = id;
        parentOf[rightChild] = id;
        pending.push_back(leftChild);
        pending.push_back(rightChild);
    }

    for (int id = 0; id < TREE_NODE_COUNT; ++id) {
        if (!node.elements[id].isEmpty() && !reachable[id]) {
            std::cout << "Repeated subtree removal test failed on case " << testCase
                      << ": non-empty node " << id << " is orphaned." << std::endl;
            return false;
        }
    }
    if (leafCount != expectedLeafCount || nodeCount != expectedNodeCount ||
        node.num_nodes != expectedNodeCount) {
        std::cout << "Repeated subtree removal test failed on case " << testCase
                  << ": expected " << expectedLeafCount << " leaves and " << expectedNodeCount
                  << " nodes, found " << leafCount << " leaves, " << nodeCount
                  << " reachable nodes, and num_nodes=" << node.num_nodes << "." << std::endl;
        return false;
    }
    return true;
}

inline bool worldNodeTreeValidationTest(const world_node& node) {
    std::cout << "worldNodeTreeValidationTest: begin." << std::endl;
    if (node.num_nodes != WORLD_NODE_TEST_ELEMENT_COUNT * 2 - 1 ||
        node.root < 0 || node.root >= TREE_NODE_COUNT) {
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

inline bool worldNodeTestSameElement(const world_element& a, const world_element& b) {
    return worldNodeTestSamePosition(a.emission, b.emission) &&
        worldNodeTestSamePosition(a.albedo, b.albedo) &&
        a.radius == b.radius &&
        worldNodeTestSamePosition(a.surface.position, b.surface.position) &&
        a.surface.size == b.surface.size &&
        worldNodeTestSamePosition(a.surface.normal, b.surface.normal) &&
        a.surface.coneSize == b.surface.coneSize &&
        a.surface.colour.x == b.surface.colour.x &&
        a.surface.colour.y == b.surface.colour.y &&
        a.surface.colour.z == b.surface.colour.z &&
        a.surface.colour.w == b.surface.colour.w &&
        a.treeHeight == b.treeHeight &&
        a.flags == b.flags;
}

inline bool worldNodeSerializationTest(const world_node& node) {
    std::cout << "worldNodeSerializationTest: begin." << std::endl;
    try {
        const save_state saved(node);
        const std::vector<uint8_t> blob = saved.serialize();
        const save_state decoded = save_state::deserialize(blob);
        const std::unique_ptr<world_node> restored(new world_node(decoded));

        if (restored->num_nodes != node.num_nodes || restored->root != node.root ||
            decoded.world_data.size() != static_cast<std::size_t>(node.root) + 1) {
            std::cout << "World node serialization test failed: restored metadata or stored element count differs."
                      << std::endl;
            return false;
        }
        for (int id = 0; id <= node.root; ++id) {
            if (!worldNodeTestSameElement(node.elements[id], restored->elements[id])) {
                std::cout << "World node serialization test failed: element " << id
                          << " differs after blob round-trip." << std::endl;
                return false;
            }
        }
    } catch (const std::exception& error) {
        std::cout << "World node serialization test failed: " << error.what() << std::endl;
        return false;
    }

    std::cout << "World node serialization test passed." << std::endl;
    return true;
}

inline bool worldNodeRemoveReinsertSiblingTest(world_node& node) {
    std::cout << "worldNodeRemoveReinsertSiblingTest: begin." << std::endl;
    bool testedElements[WORLD_NODE_TEST_ELEMENT_COUNT] = {};

    for (std::size_t testCase = 0; testCase < 16; ++testCase) {
        int removedId = -1;
        std::size_t removedElementIndex = 0;
        glm::vec3 originalSiblingPosition(0.0f);
        for (int id = 0; id <= node.root && id < node.num_nodes; ++id) {
            const world_element& element = node.elements[id];
            if (element.isEmpty() || !element.isLeaf() || !worldNodeTestIsReachable(node, id)) {
                continue;
            }

            const int siblingId = id + element.sibling();
            if (siblingId < 0 || siblingId > node.root ||
                node.elements[siblingId].isEmpty() || !node.elements[siblingId].isLeaf() ||
                !worldNodeTestIsReachable(node, siblingId)) {
                continue;
            }

            bool matchesUntestedElement = false;
            for (std::size_t i = 0; i < WORLD_NODE_TEST_ELEMENT_COUNT; ++i) {
                if (!testedElements[i] &&
                    worldNodeTestSamePosition(element.surface.position,
                                             worldNodeTestElement(i).surface.position)) {
                    removedElementIndex = i;
                    matchesUntestedElement = true;
                    break;
                }
            }
            if (!matchesUntestedElement) {
                continue;
            }

            removedId = id;
            originalSiblingPosition = node.elements[siblingId].surface.position;
            break;
        }

        if (removedId < 0) {
            std::cout << "World node remove/reinsert sibling test failed on case " << testCase
                      << ": no untested removable leaf with a leaf sibling was found." << std::endl;
            return false;
        }

        std::cout << "worldNodeRemoveReinsertSiblingTest: case " << testCase
                  << " remove(" << removedId << ") begin; element="
                  << removedElementIndex << "." << std::endl;
        node.remove(removedId);
        std::cout << "worldNodeRemoveReinsertSiblingTest: case " << testCase
                  << " remove end." << std::endl;
        if (!node.elements[removedId].isEmpty()) {
            std::cout << "World node remove/reinsert sibling test failed on case " << testCase
                      << ": remove did not empty leaf " << removedId << "." << std::endl;
            return false;
        }

        const world_element reinsertedElement = worldNodeTestElement(removedElementIndex);
        std::cout << "worldNodeRemoveReinsertSiblingTest: case " << testCase
                  << " insert(" << removedElementIndex << ") begin." << std::endl;
        node.insert(reinsertedElement);
        std::cout << "worldNodeRemoveReinsertSiblingTest: case " << testCase
                  << " insert end." << std::endl;
        testedElements[removedElementIndex] = true;

        int reinsertedId = -1;
        for (int id = 0; id <= node.root; ++id) {
            const world_element& element = node.elements[id];
            if (!element.isEmpty() && element.isLeaf() && worldNodeTestIsReachable(node, id) &&
                worldNodeTestSamePosition(element.surface.position, reinsertedElement.surface.position)) {
                reinsertedId = id;
                break;
            }
        }

        if (reinsertedId < 0) {
            std::cout << "World node remove/reinsert sibling test failed on case " << testCase
                      << ": reinserted leaf was not found." << std::endl;
            return false;
        }

        const int newSiblingId = reinsertedId + node.elements[reinsertedId].sibling();
        if (newSiblingId < 0 || newSiblingId > node.root ||
            node.elements[newSiblingId].isEmpty() || !node.elements[newSiblingId].isLeaf()) {
            std::cout << "World node remove/reinsert sibling test failed on case " << testCase
                      << ": reinserted leaf has no non-empty leaf sibling." << std::endl;
            return false;
        }

        if (!worldNodeTestSamePosition(node.elements[newSiblingId].surface.position,
                                       originalSiblingPosition)) {
            std::cout << "World node remove/reinsert sibling test failed on case " << testCase
                      << " for element " << removedElementIndex << ": original sibling was at ("
                      << originalSiblingPosition.x << ", " << originalSiblingPosition.y << ", "
                      << originalSiblingPosition.z << "), but new sibling is at ("
                      << node.elements[newSiblingId].surface.position.x << ", "
                      << node.elements[newSiblingId].surface.position.y << ", "
                      << node.elements[newSiblingId].surface.position.z << ")." << std::endl;
            return false;
        }

        std::cout << "World node remove/reinsert sibling case " << testCase
                  << " passed for element " << removedElementIndex << "." << std::endl;
    }

    std::cout << "World node remove/reinsert sibling test passed (16 cases)." << std::endl;
    return true;
}

inline bool worldNodeRepeatedSubtreeRemovalTest(world_node& node) {
    std::cout << "worldNodeRepeatedSubtreeRemovalTest: begin." << std::endl;
    const std::size_t initialLeafCount = WORLD_NODE_TEST_ELEMENT_COUNT;
    const std::size_t initialNodeCount = initialLeafCount * 2 - 1;
    if (!worldNodeNoOrphansTest(node, initialLeafCount, initialNodeCount, 0) ||
        node.elements[node.root].isLeaf()) {
        std::cout << "Repeated subtree removal test failed: fixture is not a valid internal tree."
                  << std::endl;
        return false;
    }

    const int leftChild = node.root + node.elements[node.root].leftChild();
    const int rightChild = node.root + node.elements[node.root].rightChild();
    std::vector<glm::vec3> leftPositions;
    std::vector<glm::vec3> rightPositions;
    if (!worldNodeCollectSubtreeLeafPositions(node, leftChild, leftPositions) ||
        !worldNodeCollectSubtreeLeafPositions(node, rightChild, rightPositions)) {
        std::cout << "Repeated subtree removal test failed: could not enumerate root subtrees."
                  << std::endl;
        return false;
    }

    const std::vector<glm::vec3>& subtreePositions =
        leftPositions.size() >= rightPositions.size() ? leftPositions : rightPositions;
    const std::size_t removalCount = subtreePositions.size() < 16
        ? subtreePositions.size()
        : 16;
    if (removalCount < 2) {
        std::cout << "Repeated subtree removal test failed: selected subtree has fewer than two leaves."
                  << std::endl;
        return false;
    }

    bool removedElements[WORLD_NODE_TEST_ELEMENT_COUNT] = {};
    std::size_t leavesRemaining = initialLeafCount;
    std::size_t nodesRemaining = initialNodeCount;
    for (std::size_t testCase = 0; testCase < removalCount; ++testCase) {
        int removeId = -1;
        std::size_t elementIndex = WORLD_NODE_TEST_ELEMENT_COUNT;
        for (int id = 0; id <= node.root; ++id) {
            const world_element& element = node.elements[id];
            if (element.isEmpty() || !element.isLeaf() ||
                !worldNodeTestIsReachable(node, id)) {
                continue;
            }

            for (std::size_t i = 0; i < WORLD_NODE_TEST_ELEMENT_COUNT; ++i) {
                if (!removedElements[i] &&
                    worldNodeTestSamePosition(element.surface.position,
                                              worldNodeTestElement(i).surface.position)) {
                    for (const glm::vec3& subtreePosition : subtreePositions) {
                        if (worldNodeTestSamePosition(element.surface.position, subtreePosition)) {
                            removeId = id;
                            elementIndex = i;
                            break;
                        }
                    }
                    if (removeId >= 0) {
                        break;
                    }
                }
            }
            if (removeId >= 0) {
                break;
            }
        }

        if (removeId < 0 || elementIndex >= WORLD_NODE_TEST_ELEMENT_COUNT) {
            std::cout << "Repeated subtree removal test failed on case " << testCase
                      << ": no remaining leaf from the selected subtree was found." << std::endl;
            return false;
        }

        const world_element& removedLeaf = node.elements[removeId];
        const int targetId = removeId + removedLeaf.parent();
        const int originId = removeId + removedLeaf.sibling();
        const world_element& source = node.elements[originId];
        std::cout << "worldNodeRepeatedSubtreeRemovalTest: remove(" << removeId
                  << "), element=" << elementIndex << " begin; height="
                  << removedLeaf.treeHeight << ", flags=" << removedLeaf.flags
                  << ", target=" << targetId << ", origin=" << originId
                  << ", origin height=" << source.treeHeight
                  << ", origin flags=" << source.flags
                  << ", origin size=" << source.size() << "." << std::endl;
        node.remove(removeId);
        std::cout << "worldNodeRepeatedSubtreeRemovalTest: remove end." << std::endl;
        removedElements[elementIndex] = true;
        --leavesRemaining;
        nodesRemaining -= 2;
        if (!worldNodeNoOrphansTest(node, leavesRemaining, nodesRemaining, testCase + 1)) {
            return false;
        }
    }

    std::cout << "World node repeated subtree removal test passed ("
              << removalCount << " cases)." << std::endl;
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
    world_node node = worldNodeTestsInit();
    std::cout << "worldNodeTests: fixture creation end." << std::endl;
    std::cout << "worldNodeTests: tree validation begin." << std::endl;
    const bool treeValidationPassed = worldNodeTreeValidationTest(node);
    std::cout << "worldNodeTests: tree validation end." << std::endl;
    std::cout << "worldNodeTests: bestSibling begin." << std::endl;
    const bool bestSiblingPassed = worldNodeBestSiblingTest(node);
    std::cout << "worldNodeTests: bestSibling end." << std::endl;
    std::cout << "worldNodeTests: serialization begin." << std::endl;
    const bool serializationPassed = worldNodeSerializationTest(node);
    std::cout << "worldNodeTests: serialization end." << std::endl;
    std::cout << "worldNodeTests: closest begin." << std::endl;
    const bool closestPassed = worldNodeClosestTest(node);
    std::cout << "worldNodeTests: closest end." << std::endl;
    std::cout << "worldNodeTests: remove/reinsert sibling begin." << std::endl;
    const bool removeReinsertSiblingPassed = worldNodeRemoveReinsertSiblingTest(node);
    std::cout << "worldNodeTests: remove/reinsert sibling end." << std::endl;
    std::cout << "worldNodeTests: repeated subtree removal begin." << std::endl;
    const bool repeatedSubtreeRemovalPassed = worldNodeRepeatedSubtreeRemovalTest(node);
    std::cout << "worldNodeTests: repeated subtree removal end." << std::endl;
    const bool allPassed = treeValidationPassed && bestSiblingPassed && serializationPassed &&
        closestPassed && removeReinsertSiblingPassed && repeatedSubtreeRemovalPassed;
    if (allPassed) {
        std::cout << "worldNodeTests: all tests passed." << std::endl;
    } else {
        std::cout << "worldNodeTests: failed tests:";
        if (!treeValidationPassed) { std::cout << " tree validation"; }
        if (!bestSiblingPassed) { std::cout << " bestSibling"; }
        if (!serializationPassed) { std::cout << " serialization"; }
        if (!closestPassed) { std::cout << " closest"; }
        if (!removeReinsertSiblingPassed) { std::cout << " remove/reinsert sibling"; }
        if (!repeatedSubtreeRemovalPassed) { std::cout << " repeated subtree removal"; }
        std::cout << "." << std::endl;
    }
    return allPassed;
}

#endif
