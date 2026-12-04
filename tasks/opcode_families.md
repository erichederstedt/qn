# Opcode ownership before Phase C fan-out

Planning snapshot, not an implementation or dispatch list. The pin's `quickjs-opcode.h` has 252 final `DEF` names, including short forms and `invalid`; lower-case `def` temporaries are excluded. Each final name appears in exactly one row below (omit the common `OP_` prefix). Short forms stay with their semantic family. The actual generated registry remains authoritative for what the engine supports.

The numbers come from `QN_STATS` on the 61-fixture differential corpus, mem mode. All 183 per-fixture statistics rows at the approved C1 revision `a40df57f` matched `207efbee` except timing; the completed full check and merged `main` (`01dca3da`) also agree on these totals. C1 and its guides are accepted. Refresh again from the 2,000-identity histogram at F0.

| Task / family | Assigned names | Installed instruction occurrences | Calls with a known blocker | Final opcode names |
|---|---:|---:|---:|---|
| C2 consts | 21 | 7 | 15 | `push_i32 push_const push_atom_value undefined null push_false push_true push_bigint_i32 push_minus1 push_0 push_1 push_2 push_3 push_4 push_5 push_6 push_7 push_i8 push_i16 push_const8 push_empty_string` |
| C3 locals | 39 | 27 | 54 | `push_this get_loc put_loc set_loc get_arg put_arg set_arg set_loc_uninitialized get_loc_check put_loc_check put_loc_check_init get_loc8 put_loc8 set_loc8 get_loc0_loc1 get_loc0 get_loc1 get_loc2 get_loc3 put_loc0 put_loc1 put_loc2 put_loc3 set_loc0 set_loc1 set_loc2 set_loc3 get_arg0 get_arg1 get_arg2 get_arg3 put_arg0 put_arg1 put_arg2 put_arg3 set_arg0 set_arg1 set_arg2 set_arg3` |
| C4 arith | 37 | 13 | 96 | `neg plus dec inc post_dec post_inc dec_loc inc_loc add_loc not lnot typeof mul div mod add sub shl sar shr and xor or pow lt lte gt gte eq neq strict_eq strict_neq is_undefined_or_null is_undefined is_null typeof_is_undefined typeof_is_function` |
| C5 control | 28 | 16 | 17 | `drop nip nip1 dup dup1 dup2 dup3 insert2 insert3 insert4 perm3 perm4 perm5 swap swap2 rot3l rot3r rot4l rot5l return return_undef if_false if_true goto if_false8 if_true8 goto8 goto16` |
| C6 calls | 11 | 1 | 11 | `call_constructor call tail_call call_method tail_call_method array_from apply call0 call1 call2 call3` |
| C7 props | 15 | 0 | 5 | `object get_field get_field2 put_field get_array_el get_array_el2 put_array_el define_field set_proto define_array_el check_object to_object to_propkey to_propkey2 get_length` |
| C8 closures | 21 | 0 | 533 | `fclosure get_var_ref put_var_ref set_var_ref get_var_ref_check put_var_ref_check put_var_ref_check_init close_loc fclosure8 get_var_ref0 get_var_ref1 get_var_ref2 get_var_ref3 put_var_ref0 put_var_ref1 put_var_ref2 put_var_ref3 set_var_ref0 set_var_ref1 set_var_ref2 set_var_ref3` |
| C9 globals | 8 | 0 | 37 | `get_var_undef get_var put_var put_var_init define_var check_define_var define_func delete_var` |
| E1 exceptions | 4 | 0 | 10 | `throw throw_error catch nip_catch` |
| E2 finally | 2 | 0 | 0 | `gosub ret` |
| F scope_eval | 14 | 0 | 1 | `eval apply_eval get_ref_value put_ref_value with_get_var with_put_var with_delete_var with_make_ref with_get_ref with_get_ref_undef make_loc_ref make_arg_ref make_var_ref_ref make_var_ref` |
| F classes | 20 | 0 | 0 | `private_symbol check_ctor_return check_ctor init_ctor check_brand add_brand get_super get_private_field put_private_field define_private_field get_super_value put_super_value set_name set_name_computed set_home_object define_method define_method_computed define_class define_class_computed private_in` |
| E3 / F iter | 11 | 0 | 12 | `rest append copy_data_properties for_in_start for_of_start for_in_next for_of_next iterator_get_value_done iterator_close iterator_next iterator_call` |
| F misc | 6 | 0 | 23 | `special_object regexp import delete instanceof in` |
| F resources | 5 | 0 | 0 | `using_dispose_init using_dispose using_dispose_merge using_dispose_end using_check` |
| G coroutines | 8 | 0 | 0 | `return_async for_await_of_start initial_yield yield yield_star async_yield_star await using_dispose_async` |
| B1/C1 dummy | 1 | 0 | 0 | `nop` |
| Reserved, reject | 1 | 0 | 0 | `invalid` |

**Units:** 64 static instruction occurrences across 14 successful memory installs, not 64 executed opcodes. The 814 known-blocker calls (797 unsupported-opcode + 17 unsupported-flow) are a subset of 915 fallbacks. Each call reports at most its first known blocker; zero does not establish unreachability. The remaining 101 have no blocker opcode: 21 special-frame and 80 module/coroutine activations. DLL has no generated entries at this boundary. C1 registers 72 distinct opcode entry symbols; registration is not itself proof of execution.

**Dispatch order after C1:** give D1 (DLL driver), C10 (full-gate timing), C8 and C4 the first four slots; C3 is the next family. C10 starts with the completed gate's artifacts, not a second concurrent full run. `get_var_ref0` blocked 482 calls, `strict_eq` 64, and `get_var_ref_check` 46. Re-evaluate the family order as fixes expose new first blockers. `nop` stays with the B1 dummy proof, not another registration. E3 gets first use of the `iter` family for abrupt exits; F0 assigns its remaining names. Keep G-owned resume opcodes out of ordinary lowerings.
