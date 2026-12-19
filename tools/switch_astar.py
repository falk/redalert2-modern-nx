# SPDX-License-Identifier: GPL-3.0-or-later
"""Apply the same Switch fast path to both games' generated A* units."""
import textwrap
from pathlib import Path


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

    # The verifier calls the complete search twice. Keep the original body
    # (including its own breakout label) available only in diagnostic builds.
    prefix = """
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
    source = source[:start] + prefix + source[start:body] + regular + source[end:]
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
