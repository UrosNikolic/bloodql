# Every command, and how an agent does it

Everything a person can do in the window goes through one list of commands, `Msg` in `app/main.blood`. This page says for each of them how an agent does the same. `python3 tools/commands.py` fails when a command is missing here, when a tool named here does not exist, or when agents are not told about a setting.

A new command goes into the first table when it does something. The second table is only for what moves or shows things for the person who looks at the window.

## With a tool or a setting

| How an agent does it | Commands |
| --- | --- |
| `list_connections` `get_connection` `test_connection` | Connections Connect Use Close Test |
| `add_connection` `find_connections` | Gather Linked Link Twin |
| `update_connection` | SetUp SaveForm Fill Browse Choose Paint PaintForm IntoFolder WriteRule AddRule DropRule |
| `export_connection` | Share |
| `make_link` | CopyLink |
| `remove_connection` | Forget |
| `protect_connection` | Allow Guard AllowAgents |
| `list_tables` `describe_table` | Table Inside CopyScript Reload |
| `search_schema` | Search OpenFound Hunt |
| `find_value` | Sweep |
| `arrange_columns` `list_formats` `save_format` | Columns ShowAs FormatNew |
| `run_query` `keep_filter` | Run RunAll RunOn RunAnyway Stop Filter Apply ApplyBack ClearFilter Sift OnlyValue Narrow Sort SortBy SortMore Follow FollowField FollowId LoadAll Page CopyGrant OpenRows BoardRows Read Pin Unpin PinOnly Explain Past |
| `explain_query` | PlanAdvice TurnPlan CopyPlan CopyWrong TryFix StopTrial OpenFix UseFix CopyFix |
| `export_rows` | SendOpen SendColumn SendGo Copy CopyNamed CopyAs CopyField CopyRow CopyLines ReadCopy |
| `look_at_file` `import_file` | Bring Pasted PasteHere Pasting |
| `copy_table` `copy_tables` | Trip |
| `back_up` `list_backups` `restore_backup` | Backup |
| `propose_change` | Cloud Begin Draft Done ReadEdit ReadKeep Long DropLeft DoneAside DoneBefore Null Unset AddRow CopyAsNew RemoveRow FillDown Pick Review ReviewSql Save Shape ShapeNew IndexOn ShapeType ShapeOn ShapeRule KeepShape Gone TypeName Gently Sketch Make NewName Fire People House |
| `get_diagram` | MapCopy MapSave MapOnly MapEverything MapReach MapAround MapColumns |
| `settle_link` | SayLink |
| `mark_diagram` | Scribe |
| `find_path` | MapJoin MapJoinOpen MapJoinCopy |
| `plan_schema` | DraftAsk DraftSql |
| `compare_schemas` | Compare CompareMine CompareWith CompareModel CompareAgain CompareScript CompareCopy CompareApply CompareUnsure CompareSince CompareDraw MapDiffer |
| `list_queries` `read_query` `run_saved_query` | OpenQuery OpenMarked CopyQuery Seek PlanNow |
| `save_query` | Keep NewQuery NewWith Duplicate NoteOf Belongs SnippetNew SnippetPut ExportQuery FolderNew FolderQuery |
| `rename_saved` | Rename Renamed Retitle NameTyped RetitleDone MoveTo MoveNew FolderName |
| `delete_saved` | DeleteQuery DeleteBoard DeleteOne DeleteMarked FolderGone DropTheme |
| `old_versions` | Versions PastShow PastStep PastBack PastCopy |
| `list_history` | OpenRun |
| `list_boards` `read_board` `board_guide` | OpenBoard |
| `render_board` | BoardPick |
| `starter_board` | StartBoard |
| `save_board` | KeepBoard NewBoard BoardBelongs BoardDrop BoardApart |
| `export_board` | BoardSave |
| `list_schedules` `get_run` | PlanOpen PlanRuns |
| `create_schedule` | PlanSave PlanBackup PlanMail |
| `remove_schedule` | PlanGone |
| `costly_queries` | ServerPage ServerBy ServerFind ServerLoad ServerOpen ServerCopy ServerAgain ServerSpan |
| `get_sizes` | ServerRank ServerTable ServerPlaces |
| `maintain` | Care Refill ServerCare ServerWhole |
| `get_users` | ServerPerson |
| `get_server_settings` | ServerWords ServerEvery |
| `get_notifications` | Hear |

| `get_activity` `stop_query` | ServerStop ChangeStop |
| `list_themes` `save_theme` | AddTheme ThemeText Dye |
| `get_help` | Help |
| `get_settings` `change_setting` | Settings |
| setting `theme` `follow` `theme_light` `theme_dark` | Theme FollowSystem WearFor WearSame NvimTheme |
| setting `motion` | Motion |
| setting `mascot` | Mascot |
| setting `size` `row_height` `text_font` `code_font` | Letters |
| setting `rows` | Rows |
| setting `paging` `page` | Paging PageSize |
| setting `start` | Return |
| setting `guess_links` | GuessLinks |
| setting `split` | Split |
| setting `side_wide` `aside_wide` | Panel |
| setting `go_on` | GoOn |
| setting `suggest` | Suggest |
| setting `alias` | Alias |
| setting `check` | Check |
| setting `live` | Pulse |
| setting `sql_case` `sql_wide` `sql_indent` `sql_comma` | TidySet Tidy |
| setting `vim` `vim_first` `vim_cursor` | VimOn VimFirst VimCursor |
| setting `keys` | Shortcut |
| setting `vim_keys` | VimSet VimLine VimSave VimNext VimDrop VimTake |
| setting `updates` `channel` | Renew |

## Only for the person at the window

| Why an agent needs none | Commands |
| --- | --- |
| It chooses, scrolls or drags what is on screen | Select Move Beside ScrollTo Wheel Grab Cell SpanDown SpanMove SpanUp SpanStep SpanAll Side Resize Row Flip FoldShut InList Tip GoColumn Sidebar SheetWheel SendWheel ServerWheel ServerRows OfferWheel FilterKey MenuWheel ReadScroll ReadTo ReadStep ReadPart ReadFold ReadFoldAll ReadSearch ReadFind ReadNext ReadFocus ReadBack ReadNeat LongFocus Remarks AnswerFace PickAnswer NextAnswer ChartUse ChartBy ChartShow ChartOver ChartTo PlanStep PlanShow BoardWheel |
| It opens, closes or sets out a page, a tab, a menu or a folder | Show Back Turn TableTab SettingsPage AgentSettings Agent AgentKind CopySetup ShowDesk CloseDesk CloseThis CloseOthers NextDesk Reopen Menu MenuPick MenuStep MenuType MenuEnter MenuClose Switcher Folder Mark MapMenu BoardMenu BoardCode CodeBoard BoardWall OtherBoards CompareClose CloseShape DraftClose MapJoinClose GoneOpen GoBack JobStep JobShow JobOpen JobPath JobOver JobClose ServerFrom |
| It brings DuckDB's engine with a click, which `bloodql get duckdb` does without a window | Engine |
| It moves about in the diagram | MapDown MapMove MapUp MapWheel MapZoom MapFit MapPick MapTidy Lay Draw MapStep MapLeave MapLasso MapTick MapTickAll MapField MapSmall |
| It moves tiles or saved things by hand | ShelfHold ShelfDrag ShelfDrop ShelfLet BoardHold BoardDrag BoardLet BoardOver |
| It types or edits text in the editor | Key CellKey Typed Press PressLine CodeWheel CodeDo CodeMenu Let FoldLine Folds Gutter FindOpen FindStep FindText FindWith FindFlag FindSwap FindTo FindClose Spot SpotStep SpotFix OfferTake VimLate VimWait Put IntoTyped CellMenu |
| It puts the keyboard somewhere | FocusCell FocusTable FocusBack FocusCode FocusFilter FocusProof FocusDoor FocusRule FocusMapName FocusMenu FocusRetitle FocusName FocusLink FocusLogin FocusShape FocusSign FocusFolder FocusMissing SeekFocus PastFocus |
| It goes back before anything is saved | CancelCell Undo UndoAll SaveStop FateLeave UndoShape RetitleStop TakeBack Retrace UndoneOver AskForget JobStop |
| It watches a table for new rows, which an agent does by running its query again | Vigil |
| The app does it by itself | Woke Sized Tick Beat WaitStep LockTick BoardTime Changed PayOwed RowsSlow SaveSlow FateAsk ComeBack Nothing ServerTime |
| Values a person types into the names of their own query, which agents pass as `values` | BlankText BlankWant BlankHow BlankKeep BlankGo |
| It opens, moves, zooms or closes a window | Window ZoomWindow FrameAsk ShutWindow |
| It does another command by its shortcut | Chord |
| The assistant in the window, which is an agent itself | Talk |

## Only a person may

| Why | Commands |
| --- | --- |
| Passwords and codes are typed by a person, and a test message goes out with them | Answer AnswerUser Unlock Sign SignOut DoorTyped DoorGo ProofTyped ProofGo ProofStop PlanTry |
| It says yes or no to an agent | Decide |
| It shows or hides on screen what agents never see | Stored Reveal LogCopy LogShow Conceal LockNow |
| A value of a connection can be a key, so a person gives it | HideValue |
| An open transaction belongs to who began it, and agents send all statements of a change together | HandOn EndOpen LeaveWith LeaveStay |
| History is the person's own record, so agents cannot remove from it | ForgetRun ClearHistory |
| A named view is how somebody likes to look at the diagram | MapView MapForget MapName MapTyping MapKeep |
| It ends the app | Quit QuitNow |

## Settings agents are not told

| Setting | Why |
| --- | --- |
| `was_dark` `was_still` | What the computer said last |
| `motion_by` | It is `motion` in the file and for agents |
| `updates_skip` `version` `query` | What the app remembers for itself |
| `assistant` `assistant_address` | They decide who reads the database, so a person chooses |
