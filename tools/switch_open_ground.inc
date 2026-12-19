			// SPDX-License-Identifier: GPL-3.0-or-later
			// Only level, unreserved ground. For a normal step the reverse
			// neighbour used by Can_Enter_Cell is exactly *working_from.
			// Both cells must be clear of tunnels and bridge decks.
			MoveType move;
			if (neighbor_cell->Flag.Composite == 0 && !neighbor_cell->Cell_Occupier(false) &&
			    neighbor_cell->InfType == HOUSE_NONE && neighbor_cell->Overlay == OVERLAY_NONE &&
			    !neighbor_cell->IsUnderBridge && CurrentCellHeight == neighbor_cell->Height &&
			    face != TUNNEL && neighbor_cell->Tube == TUBE_NONE &&
			    !(*working_from)->IsUnderBridge && (*working_from)->Tube == TUBE_NONE &&
			    !is_train && (foot->RTTI == RTTI_INFANTRY ||
			        (foot->RTTI == RTTI_UNIT && static_cast<UnitClass *>(foot)->Class->MovementRestrictedTo == LAND_NONE)) &&
			    Map.In_Local_Radar(neighbor_cell)) {
				// Infantry bypass terrain cost while tethered. Vehicles still
				// need the locomotor verdict, including tunnel locomotion.
				if (foot->RTTI == RTTI_INFANTRY) {
					auto *infantry = static_cast<InfantryClass *>(foot);
					move = !infantry->IsTethered && Ground[neighbor_cell->Land_Type()].Cost[infantry->Class->Speed] == 0
					       ? MOVE_NO : MOVE_OK;
				} else {
					auto *unit = static_cast<UnitClass *>(foot);
					move = unit->FootClass::Can_Enter_Cell(neighbor_cell, face, CurrentCellHeight, *working_from, UseLocomotorEnterCheck);
					if (move != MOVE_NO && Ground[neighbor_cell->Land_Type()].Cost[unit->Class->Speed] == 0)
						move = MOVE_NO;
				}
#ifdef RA2_SWITCH_VERIFY_PATHS
				++open_checks;
				if (move != foot->Can_Enter_Cell(neighbor_cell, face, CurrentCellHeight, *working_from, UseLocomotorEnterCheck)) {
					fprintf(stderr, "Open-ground mismatch at (%d,%d), facing %d\n", neighbor_id.X, neighbor_id.Y, int(face));
					fflush(stderr);
					__builtin_trap();
				}
#endif
			} else {
				move = foot->Can_Enter_Cell(neighbor_cell, face, CurrentCellHeight, *working_from, UseLocomotorEnterCheck);
			}
