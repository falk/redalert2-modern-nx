# SPDX-License-Identifier: GPL-3.0-or-later
"""Apply the same Switch fast path to both games' generated A* units."""
import textwrap
from pathlib import Path


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Expected once in A*: {old.strip()}')
    return text.replace(old, new)


def compact(fast):
    """Keep the search marks of a cell in one record and remember dead cells.

    Within one search the map does not change, so a neighbour that can only
    lead to `continue` again is skipped before its CellClass is loaded:
    - both height layers visited. A cell without a bridge has one layer, so
      visiting it, or finding it outside the corridor, closes both.
    - entry denied. Without tunnels the verdict depends on the cell and, via
      Can_Reach, on the search height and the height, bridge and ramp of the
      cell we come from. These form the key.
    The goal is never skipped: it can end the search when it is blocked.
    """
    for layer, field in (('RegularVisited', 'ground'), ('RegularBridgeVisited', 'bridge')):
        for index in ('start_index', 'neighbor_index'):
            fast = replace_once(fast, f'{layer}[{index}] = UniqueID;', f'search_cells[{index}].{field} = UniqueID;')
    fast = replace_once(fast, 'bool visited = Is_Visited(0, base_level, node_index);',
                        'bool visited = (base_level ? mark.ground : mark.bridge) == UniqueID;')
    fast = replace_once(fast, 'RegularVisited[node_index] = UniqueID;',
                        'mark.ground = UniqueID;\n'
                        '\t\t\t\t\tif (!neighbor_cell->IsUnderBridge && working_to != to_pptr) mark.bridge = UniqueID;')
    fast = replace_once(fast, 'RegularBridgeVisited[node_index] = UniqueID;', 'mark.bridge = UniqueID;')
    # Costs are only read back at the goal.
    for costs in ('RegularMovementCosts', 'RegularBridgeMovementCosts'):
        fast = replace_once(fast, f'{costs}[node_index] = new_node->MovementCost;',
                            f'if (working_to == to_pptr) {costs}[node_index] = new_node->MovementCost;')

    # Only a tunnel mouth has a ninth neighbour.
    loop = fast.index('\twhile (working_node && tries < max_loops) {')
    begin = fast.index('\t\tfor (face = FACING_FIRST;', loop)
    finish = fast.index('\n', begin)
    fast = fast[:begin] + """\t\tCellClass const * const from_cell = *working_from;
		int const from_key = !rememberable || from_cell->Tube != TUBE_NONE ? -1 :
			(CurrentCellHeight & 0xFFF) << 12 | (unsigned char)from_cell->Height << 2 |
			(from_cell->IsUnderBridge ? 2 : 0) | (from_cell->Ramp ? 1 : 0);
		FacingType const last_face = from_cell->Tube != TUBE_NONE ? (FacingType)TUNNEL : (FacingType)(FACING_COUNT - 1);
		for (face = FACING_FIRST; face <= last_face; face++) {""" + fast[finish:]
    fast = replace_once(fast, '\twhile (working_node && tries < max_loops) {', """\tbool const rememberable = foot->RTTI == RTTI_UNIT || foot->RTTI == RTTI_INFANTRY;

	while (working_node && tries < max_loops) {""")
    fast = replace_once(fast, '\t\t\tbool base_level = ', """\t\t\tSearchCell & mark = search_cells[node_index];
			if (face != TUNNEL && working_to != to_pptr) {
				if (mark.ground == UniqueID && mark.bridge == UniqueID) continue;
				if (mark.denied == UniqueID && mark.key == from_key) {
#ifdef RA2_SWITCH_VERIFY_PATHS
					++denied_skips;
					if (foot->Can_Enter_Cell(neighbor_cell, face, CurrentCellHeight, *working_from, UseLocomotorEnterCheck) != MOVE_NO) {
						fprintf(stderr, "Denied-cell mismatch at (%d,%d), facing %d\\n", neighbor_id.X, neighbor_id.Y, int(face));
						fflush(stderr);
						__builtin_trap();
					}
#endif
					continue;
				}
			}

			bool base_level = """)
    corridor = fast.index('fine_final_ids[subzone_id] != UniqueID && base_level')
    skip = fast.index('continue;', corridor)
    fast = fast[:skip] + """if (!neighbor_cell->IsUnderBridge && working_to != to_pptr) mark.ground = mark.bridge = UniqueID;
				""" + fast[skip:]
    fast = replace_once(fast, '\n\t\t\tif (move < MOVE_NO) {\n\t\t\t\tif (visited) continue;', """
			if (move == MOVE_NO && from_key != -1 && face != TUNNEL && neighbor_cell->Tube == TUBE_NONE) {
				mark.denied = UniqueID;
				mark.key = from_key;
			}
			if (move < MOVE_NO) {
				if (visited) continue;""")
    return fast


def search_storage(source):
    """Allocate and clear the records with the engine's own tables."""
    guard = '\n#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)\n'
    clear = source.index('void AStarClass::Clear(void)')
    wrap = source.index('if (UniqueID == 0) {', clear) + len('if (UniqueID == 0) {')
    if wrap > source.index('\n}', clear):
        raise ValueError('Unexpected A* stamp reset')
    source = source[:wrap] + guard + '\t\tif (search_cells) memset(search_cells, 0, sizeof(SearchCell) * MapCellStride * MapCellStride);\n#endif' + source[wrap:]
    resize = source.index('void AStarClass::Update_Map_Dimensions(')
    line = '\tRegularVisited = new int[count];'
    alloc = source.index(line, resize) + len(line)
    return source[:alloc] + guard + '\tdelete[] search_cells;\n\tsearch_cells = new SearchCell[count]();\n#endif' + source[alloc:]


def transform(source):
    start = source.index('PathStruct * AStarClass::Find_Path_Regular(')
    body = source.index('\n{', start) + 2
    end = source.index('\n}', body)
    original = source[body:end]
    zones = original.index('\t\t\tCellSubzoneStruct ')
    visited = original.index('\t\t\tif (base_level && Is_Visited', zones)
    enter = original.index('\t\t\tMoveType move = foot->Can_Enter_Cell', visited)
    cost = original.index('\t\t\tfloat movement_cost;', enter)
    accepted = original.index('\t\t\tif (move < MOVE_NO) {', cost)
    create = original.index('\t\t\t\tRegularOpenNode * new_node', accepted)
    if 'if (Is_Visited(0, base_level, node_index))' not in original[accepted:create]:
        raise ValueError('A* no longer discards accepted visits unconditionally')

    # A visited non-goal cannot enqueue a node, advance the corridor or
    # trigger the blocked-goal exit. Avoid touching the separate cost and
    # subzone arrays for those hits. The goal retains both original checks.
    fast = original[:zones] + """
			bool visited = Is_Visited(0, base_level, node_index);
			if (visited) {
				if (working_to != to_pptr) {
#ifdef RA2_SWITCH_VERIFY_PATHS
					++path_skips;
#endif
					continue;
				}
				float prior = base_level ? RegularMovementCosts[node_index] : RegularBridgeMovementCosts[node_index];
				if (working_node->MovementCost + 1.009 > prior) continue;
			}
""" + original[zones:visited] + original[enter:cost] + """
			if (move < MOVE_NO) {
				if (visited) continue;
""" + textwrap.indent(original[cost:accepted], '\t') + original[create:]

    admission = original[enter:original.index('\n', enter)]
    if fast.count(admission) != 1 or 'foot->Can_Enter_Cell(' not in admission:
        raise ValueError('Unexpected cell admission check')
    fast = fast.replace(admission, Path(__file__).with_name('switch_open_ground.inc').read_text())

    fast = compact(fast)

    # The verifier calls the complete search twice. Keep the original body
    # (including its own breakout label) available only in diagnostic builds.
    prefix = """
#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)
namespace {
struct SearchCell { int ground, bridge, denied, key; };
SearchCell *search_cells;
}
#endif
#ifdef RA2_SWITCH_VERIFY_PATHS
#include "switch_paths.inc"
#endif
"""
    regular = """
#if !defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)
#ifdef RA2_SWITCH_VERIFY_PATHS
	if (verify_reference)
#endif
	{""" + original.replace('breakout', 'reference_breakout') + """
	}
#endif
#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)
""" + fast + """
#endif"""
    source = search_storage(source[:start] + prefix + source[start:body] + regular + source[end:])
    body = source.index('\n{', source.index('PathStruct * AStarClass::Find_Path(')) + 2
    return source[:body] + """
#ifdef RA2_SWITCH_VERIFY_PATHS
	if (!verify_running) {
		return verify_paths(from, to, [&]() {
			return Find_Path(from, to, foot, moves, max_loops, mzone, avoidance);
		});
	}
#endif
""" + source[body:]


def speculate(source):
    """Reuse the pinned one-level implementation, including its queue tie order."""
    start = source.index('bool AStarClass::Find_Path_Hierarchical(')
    loop = source.index('\n\tint subzone_level = SUBZONE_COARSE;', start)
    body = source.index('\n', loop + 1)
    end = source.index('\n\t}\n\treturn(true);', body)
    level = source[body:end]
    for key, private in [('HierOnPath[subzone_level + 1]', 'job->parent'),
                         ('HierOnPath[subzone_level]', 'job->final'),
                         ('HierOpened[subzone_level]', 'job->opened'),
                         ('HierCosts[subzone_level]', 'job->cost')]:
        if level.count(key) != 1:
            raise ValueError(f'Unexpected hierarchical storage: {key}')
        level = level.replace(key, f'(job ? {private} : {key})')
    level = level.replace('AStarHierarchicalNode * new_node =',
                          'if (job && node_count>=10000) return false;\n\t\t\t\t\t\t\tAStarHierarchicalNode * new_node =')
    level = level.replace('int path_count = tail_node->Depth + 1;',
                          'int path_count = tail_node->Depth + 1;\n\t\t\tif (job && path_count>500) return false;')
    impl = Path(__file__).with_name('switch_predict.inc').read_text().replace('@level@', level)
    guard = '#ifdef RA2_SWITCH_SPECULATIVE_PATHS\n'
    return (source[:start] + guard + '#include "speculative_paths.inc"\n#endif\n' +
            source[start:loop] + '\n' + guard + impl + '#endif' + source[loop:])


def generate(source):
    # Speculation copies the search body for two independent workers. Only
    # instrument the final serial loop, never those private searches.
    source = speculate(transform(source))
    guard = '#if defined(__SWITCH__) || defined(RA2_SWITCH_VERIFY_PATHS)\n'

    def guarded(code):
        return '\n' + guard + code.rstrip() + '\n#endif\n'

    def snippet(name):
        return guarded(Path(__file__).with_name('switch_' + name + '.inc').read_text())

    reset = source.index('void AStarClass::Reset(void)')
    body = source.index('\n{', reset) + 2
    loop = source.rindex('\n\tint subzone_level = SUBZONE_COARSE;')
    create = source.index('\n\t\t\tint node_count = 0;', loop)
    failure = source.index('\n\t\t\t\treturn(false);', source.index('if (best_node == NULL)', create))
    done = source.index('\n\t\t}', source.index('HierSubzonePath[subzone_level][0] = tail_node->SubzoneID;', failure))
    eligibility = """
    static_assert(sizeof(HierSubzonePath[0]) / sizeof(unsigned short) == ra2switch::RouteCache::limit,
                  "Unexpected subzone path capacity");
    if (route_frame != Frame) {
        ra2_invalidate_routes();
        route_frame = Frame;
    }
    bool reusable = !avoid_threats && unsigned(mzone) < sizeof(MZonePassability) / sizeof(MZonePassability[0]);
    for (int l = 0; l < SUBZONE_COUNT; ++l)
        if (HierBannedEdges[l].Count()) reusable = false;
#ifdef RA2_SWITCH_VERIFY_PATHS
    if (verify_reference) reusable = false;
#endif
"""
    # A cached success must also be reported if a fresh solve fails.
    check = """
#ifdef RA2_SWITCH_VERIFY_PATHS
                if (hit) {
                    fprintf(stderr, "A* cached unreachable corridor at level %d\\n", subzone_level);
                    fflush(stderr);
                    __builtin_trap();
                }
#endif"""
    return (source[:reset] + snippet('routes') + source[reset:body] +
            guarded('\tra2_invalidate_routes();') + source[body:loop] + guarded(eligibility) +
            source[loop:create] + snippet('lookup') + source[create:failure] + check +
            source[failure:done] + snippet('remember') + source[done:])
