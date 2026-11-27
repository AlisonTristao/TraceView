# lib/dashboard — the dashboard (traceview_dashboard)

The canvas and every widget kind. Knows no devices or transports: widgets
are bound by config (`deviceId`, `sourceId`, `topicId`, `fieldId` plus the
names) and fed samples from outside. Manual: `docs/DASHBOARD.md`.

## Grid and items
| File | What |
|---|---|
| `dashboardgrid.h` | The canvas: items as canvas fractions per breakpoint, edit mode, selection, groups, drag/resize, undo, JSON |
| `dashboardgrid.cpp`, `_edit.cpp`, `_layout.cpp`, `_input.cpp`, `_p.h` | Its implementation: items, selection, JSON; user edits and the apply* functions undo commands call; precision, canvas size, geometry, placement; painting, mouse, drag/resize; shared constants (`kGridSpecs`) |
| `dashboardcell.h` | Chrome around one widget: header, gear menu, connection dot, selection |
| `dashboarditem.h` | One item's type, config and geometry per breakpoint (Small/Medium/Large) |
| `dashboardcommands.h` | QUndoCommands for every grid mutation |
| `dashboardwidget.h` | Base class of every widget kind (config, header controls, view options) |
| `widgetregistry.h` | Type id -> factory + config editor factory. Register new kinds here |
| `widgetagenthelp.h` | Config docs per type for the MCP `list_widget_types` (required per type) |
| `widgetconfigeditor.h` | Base of the properties-panel editors + device/topic/field combo helpers |
| `widgetviewoption.h` | One gear-menu entry |
| `bindingresolver.h` | Re-points a config's ids from its topic/field names (names are the binding) |
| `topicsampledispatcher.h`, `telemetryconsumer.h` | Sample delivery to widgets; multi-topic widgets |
| `repaintclock.h`, `paintframecounter.h` | Shared repaint tick; debug FPS counter |
| `layoutadvisor.h` | Size/overlap rules and dashboard review (`docs/LAYOUT.md`) |

## widgets/
| Kind | Files |
|---|---|
| Chart bases (StyledChartWidget, ChartWidgetBase) | `chartwidgets.h` declares every chart; `chartwidgets.cpp`, `chartwidgets_p.h` (shared helpers) |
| Line, bar, gauge charts (`dummy_*` type ids, kept for saved files) | `linechartwidget.cpp`, `barchartwidget.cpp`, `gaugewidget.cpp` (ring/bar/number shapes), `gaugeinstruments.cpp` (meter, VU, dial, edgewise, counter, displays), `gaugepainting_p.h`; editors `chartconfigeditor.h`, `gaugeconfigeditor.h`; `chartdata.h` (pure, tested) |
| Chart look | `chartstyle.h` (style tokens), `chartpainting.h` (paint blocks), `chartscale.h` (tick math). `docs/CHART_STYLE.md` |
| Controls (push button, toggle, slider, LED) | `controlwidgets.h`, `controlconfigeditor.h`, `controldata.h`, `controlstyle.h`, `controlpainting.h`. `docs/CONTROL_STYLE.md` |
| Serial monitor | `serialmonitorwidget.h`, `serialterminalwidget.h`, `terminaltabbar.h`, `serialmonitorconfigeditor.h` |
| Robot log | `robotlogwidget.h`, `robotlogmodel.h`, `robotlogconfigeditor.h` |
| Text board (text and camera matrix) | `textboardwidget.h`, `textboardconfigeditor.h` |
| Audio spectrum/spectrogram | `audioanalyzerwidget.h`, `audiostreamwidget.h`, `audiostream.h` (pure, tested), `audioplayback.h`, `audiospectrumconfigeditor.h` |
| Chat (visual only) | `chatwidget.h`, `chatconfigeditor.h` |

## scenes/
Scene widget hosting a SceneRenderer bound to named inputs:
`scenewidget.h`, `sceneregistry.h`, `scenerenderer.h`, `sceneconfigeditor.h`;
scenes `diffdrivescene.h` (line follower) and `furutascene.h` (pendulum).
