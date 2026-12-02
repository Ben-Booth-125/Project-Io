#pragma once

#include "entity.hpp"
#include "orbital_node.hpp"

#include <set>

struct world;

// ---------------------------------------------------------------------------
// Comms coverage (BL-1587) — a nation's reach in near space
// ---------------------------------------------------------------------------
// docs/economy/SPACE_ASSETS.md § Comms coverage. Coverage is DERIVED, never
// stored: a pure function of the world's assets and stations.
//
//   * the nation's home body's low and high orbit, always;
//   * every node of a body an ACTIVE Comms satellite of the nation orbits;
//   * a WORKING Comms relay module's station node and every node one link away.
//
// Coverage gates REACH only (NR-1284 retired signal delay): the Observatory maps
// the bodies in it, and the UI draws it. No order and no data waits on it.
// ---------------------------------------------------------------------------

/// Every node in @p nation's comms coverage, ascending.
std::set<orbital_node> space_coverage(const world& w, entity_id nation);

/// Is @p node in @p nation's comms coverage?
bool space_node_covered(const world& w, entity_id nation, orbital_node node);
