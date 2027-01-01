#include "signal_expr.h"

#include "ecuio/signals.h"
#include "signal_file_build.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace ecuio_sf {

std::string chain_words(const std::vector<std::string>& chain)
{
    std::string words;
    for (size_t k = 0; k < chain.size(); ++k) {
        words += (k == 0 ? "" : ", which reads ") + q(chain[k]);
    }
    return words;
}

std::vector<std::string> deepest_chain(const std::vector<chain_node>& nodes,
                                       const std::vector<std::string>& names,
                                       const std::vector<uint32_t>& depth,
                                       size_t from)
{
    std::vector<std::string> chain;
    size_t at = from;
    while (at != kNoNode) {
        chain.push_back(names[at]);
        size_t next = kNoNode;
        const ecuio_computed_t* p = nodes[at].program;
        for (uint32_t k = 0; p != nullptr && k < p->input_count &&
                             k < ECUIO_COMPUTED_MAX_INPUTS;
             ++k) {
            for (size_t j = 0; j < nodes.size(); ++j) {
                if (nodes[j].id == p->input_ids[k] &&
                    nodes[j].program != nullptr && depth[j] + 1 == depth[at]) {
                    next = j;
                    break;
                }
            }
            if (next != kNoNode) {
                break;
            }
        }
        at = next;
    }
    return chain;
}

std::string too_deep_words(const std::string& name, uint32_t depth,
                           const std::vector<std::string>& chain)
{
    return ": that puts " + q(name) + " " + std::to_string(depth) +
           " computed signals deep: a chain goes " +
           std::to_string(ECUIO_COMPUTED_MAX_DEPTH) +
           " deep at most, through " + chain_words(chain);
}

std::string reads_deep_base_words(const std::vector<std::string>& chain,
                                  uint32_t depth)
{
    const std::string words = "the program reads " + chain_words(chain);
    return words + " (" + std::to_string(depth - 1) +
           " computed signals deep): that puts the program " +
           std::to_string(depth) + " deep, and a chain goes " +
           std::to_string(ECUIO_COMPUTED_MAX_DEPTH) + " deep at most";
}

namespace {

std::string named(const chain_node& node)
{
    return node.key != nullptr ? "signal " + q(*node.key)
                               : std::string("the expression");
}

std::vector<std::vector<size_t>>
chain_reads(const std::vector<chain_node>& nodes)
{
    const size_t n = nodes.size();
    std::vector<std::pair<uint16_t, size_t>> by_id(n);
    for (size_t i = 0; i < n; ++i) {
        by_id[i] = {nodes[i].id, i};
    }
    std::sort(by_id.begin(), by_id.end());
    std::vector<std::vector<size_t>> reads(n);
    for (size_t i = 0; i < n; ++i) {
        if (nodes[i].program == nullptr) {
            continue;
        }
        const ecuio_computed_t& c = *nodes[i].program;
        for (uint32_t k = 0; k < c.input_count; ++k) {
            const auto it =
                std::lower_bound(by_id.begin(), by_id.end(),
                                 std::pair<uint16_t, size_t>{
                                     static_cast<uint16_t>(c.input_ids[k]), 0});
            if (it != by_id.end() && it->first == c.input_ids[k] &&
                nodes[it->second].program != nullptr) {
                reads[i].push_back(it->second);
            }
        }
    }
    return reads;
}

std::vector<uint32_t>
settled_depths(const std::vector<chain_node>& nodes,
               const std::vector<std::vector<size_t>>& reads)
{
    const size_t n = nodes.size();
    std::vector<uint32_t> depth(n, 0);
    std::vector<size_t> waiting(n, 0);
    std::vector<std::vector<size_t>> readers(n);
    std::vector<size_t> ready;
    for (size_t i = 0; i < n; ++i) {
        if (nodes[i].program == nullptr) {
            continue;
        }
        waiting[i] = reads[i].size();
        for (const size_t j : reads[i]) {
            readers[j].push_back(i);
        }
        if (waiting[i] == 0) {
            ready.push_back(i);
        }
    }
    for (size_t at = 0; at < ready.size(); ++at) {
        const size_t i = ready[at];
        uint32_t d = 1;
        for (const size_t j : reads[i]) {
            d = std::max(d, depth[j] + 1);
        }
        depth[i] = d;
        for (const size_t r : readers[i]) {
            if (--waiting[r] == 0) {
                ready.push_back(r);
            }
        }
    }
    return depth;
}

std::vector<size_t> way_round(const std::vector<std::vector<size_t>>& reads,
                              size_t i)
{
    const size_t n = reads.size();
    std::vector<size_t> from(n, n);
    std::vector<size_t> queue(reads[i]);
    for (const size_t j : reads[i]) {
        from[j] = i;
    }
    for (size_t at = 0; at < queue.size() && from[i] == n; ++at) {
        for (const size_t j : reads[queue[at]]) {
            if (from[j] == n) {
                from[j] = queue[at];
                queue.push_back(j);
            }
        }
    }
    if (from[i] == n) {
        return {};
    }
    std::vector<size_t> path{i};
    for (size_t j = from[i]; j != i; j = from[j]) {
        path.push_back(j);
    }
    return path;
}

chain_refused circle_refused(const std::vector<chain_node>& nodes,
                             const std::vector<size_t>& path,
                             const std::vector<uint32_t>& depth)
{
    const size_t i = path[0];
    std::string words = "signal " + q(*nodes[i].key);
    std::vector<size_t> circle{i};
    for (size_t k = path.size(); k-- > 1;) {
        words += (k + 1 == path.size() ? " reads " : ", which reads ") +
                 q(*nodes[path[k]].key);
        circle.push_back(path[k]);
    }
    words += (path.size() == 1 ? " reads " : ", which reads ") +
             q(*nodes[i].key) + ": computed signals can't read in a circle";
    return chain_refused{i, words, circle, depth};
}

}

std::vector<uint32_t> chain_depths(const std::vector<chain_node>& nodes)
{
    const std::vector<std::vector<size_t>> reads = chain_reads(nodes);
    std::vector<uint32_t> depth = settled_depths(nodes, reads);
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].program == nullptr) {
            continue;
        }
        if (depth[i] > ECUIO_COMPUTED_MAX_DEPTH) {
            throw chain_refused{
                i,
                named(nodes[i]) + " sits " + std::to_string(depth[i]) +
                    " computed signals deep: a chain goes " +
                    std::to_string(ECUIO_COMPUTED_MAX_DEPTH) + " deep at most",
                {},
                depth};
        }
        if (depth[i] != 0) {
            continue;
        }
        const std::vector<size_t> path = way_round(reads, i);
        if (!path.empty()) {
            throw circle_refused(nodes, path, depth);
        }
    }
    return depth;
}

}
