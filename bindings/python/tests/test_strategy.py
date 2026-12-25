"""Fog of war, selection and group orders (mirrors tests/c/test_c_strategy.c)"""

import math

import pytest

import mge
from mge import FogState, Formation, SelectMode, Vec2, Vec3


@pytest.fixture
def world():
    app = mge.Application(headless=True)
    yield app.world


def test_fog(world):
    fog = mge.FogOfWar(6, 1)
    with pytest.raises(ValueError):
        mge.FogOfWar(0, 1)
    with pytest.raises(ValueError):
        mge.FogViewer(team=8)
    assert fog.size == (6, 1)
    fog.set_height((2, 0), math.inf)
    before = fog.revision
    fog.look(1, (0, 0), mge.FogViewer(3))
    assert fog.revision != before
    assert [fog.state((x, 0)) for x in (0, 2, 3)] == [FogState.VISIBLE, FogState.VISIBLE, FogState.HIDDEN]
    fog.look(2, (0, 0), mge.FogViewer(9, team=1, eye_height=math.inf))
    assert fog.visible((5, 0), 1) and not fog.visible((5, 0))
    fog.share_sight(1, 0)
    assert fog.visible((5, 0))
    fog.share_sight(1, 0, False)

    picture = mge.FogPicture()
    assert picture.pixels == b"" and picture.update(fog, 0, 0)
    assert picture.pixels[3] == 0 and picture.pixels[5 * 4 + 3] == 255
    assert not picture.update(fog, 0, 0)

    fog.forget(1)
    assert fog.state((0, 0)) == FogState.EXPLORED
    other = mge.FogOfWar(6, 1)
    assert not other.load("{") and not other.load("{}") and other.load(fog.save())
    assert other.state((2, 0)) == FogState.EXPLORED and other.state((3, 0)) == FogState.HIDDEN
    other.explore((3, 0))
    assert other.state((3, 0)) == FogState.EXPLORED and other.state((4, 0)) == FogState.HIDDEN
    other.explore_all()
    assert other.state((4, 0)) == FogState.EXPLORED

    scout = world.create()
    world.add(scout, mge.Transform(position=Vec3(-1.75, 0, 0.25)))
    world.add(scout, mge.FogViewer(1))
    fog.update(world, origin=(-4, 0), cell_size=0.5)
    assert fog.visible((4, 0)) and not fog.visible((1, 0))
    world.get(scout, mge.FogViewer).radius = 3
    fog.update(world, origin=(-4, 0), cell_size=0.5)
    assert fog.visible((2, 0))
    with pytest.raises(ValueError):
        fog.update(world, cell_size=0)


def test_selection(world):
    # From above: 100 pixels for a unit, x to the right and z down
    matrix = mge.Mat4([0.25, 0, 0, 0, 0, 0, -0.01, 0, 0, -0.25, 0, 0, 0, 0, 0.5, 1])
    view = mge.ScreenView(matrix, 800, 800)
    point, radius = view.project(Vec3(1, 0, -2), 0.5)
    assert (point.x, point.y, radius) == pytest.approx((500, 200, 50))
    place = view.ground(point)
    assert (place.x, place.y, place.z) == pytest.approx((1, 0, -2))
    units = []
    for i in range(4):
        units.append(world.create())
        world.add(units[i], mge.Transform(position=Vec3(-2.5 + i, 0, -2.5)))
        world.add(units[i], mge.Selectable(0.4, team=1 if i == 3 else 0, kind=i % 2, priority=1))
    first, second, nothing = Vec2(150, 150), Vec2(250, 150), Vec2(700, 700)
    selection = mge.Selection()
    assert selection.click(world, view, first) == units[:1]
    assert world.get(units[0], mge.Selectable).selected
    assert selection.click(world, view, second, SelectMode.ADD) == units[:2]
    selection.store(world, 4)
    assert selection.click(world, view, second, SelectMode.TOGGLE) == units[:1]
    assert selection.click(world, view, nothing) == []
    assert not selection.recall(world, 5) and selection.recall(world, 4)
    assert selection.entities(world) == units[:2]
    assert selection.kind_at(world, view, first) == [units[0], units[2]]
    assert selection.box(world, view, Vec2(300, 300), Vec2(100, 100)) == units[:2]
    assert selection.select(world, units) == units[:3]
    assert selection.select(world, []) == []
    assert view.entity_at(world, first) == units[0] and view.entity_at(world, nothing) is None
    selection.team = -1
    assert len(selection.select(world, units)) == 4
    world.destroy(units[3])
    assert selection.entities(world) == units[:3]


def test_the_view_of_the_app():
    app = mge.Application(headless=True)
    assert isinstance(app.screen_view, mge.ScreenView)


def test_group_orders(world):
    offsets = mge.formation_offsets(Formation.WEDGE, 3, 2)
    assert [(o.x, o.y) for o in offsets] == [(0, 1), (-1, -1), (1, -1)]
    with pytest.raises(ValueError):
        mge.GroupOrders(16, 16, [1.0])
    orders = mge.GroupOrders(16, 16, [1.0] * 256, origin=(-4, -4), cell_size=0.5)
    for x in range(14):
        orders.set_cost((x, 6), 0)  # A wall, open to the right
    units = []
    for i in range(4):
        units.append(world.create())
        world.add(units[i], mge.Transform(position=Vec3(-2.5 + i, 0, -2.5)))
        world.add(units[i], mge.NavAgent(max_speed=4))
    target = Vec3(2.5, 0, 0.5)
    assert orders.move(world, units, target, Formation.LINE, facing=Vec2(0, 1)) == 4
    assert orders.move(world, units[3:], target, queue=True) == 1
    assert len(world.get(units[3], mge.UnitOrders).places) == 2
    orders.stop(world, units[3:])
    world.get(units[2], mge.UnitOrders).hold = True
    for _ in range(30):
        orders.step(world, 1 / 60)
    assert world.get(units[0], mge.NavAgent).velocity.x > 1
    for _ in range(370):
        orders.step(world, 1 / 60)
    at = [world.get(u, mge.Transform).position for u in units]
    assert at[0].z == pytest.approx(0.5, abs=0.1) and at[1].z == pytest.approx(0.5, abs=0.1)
    assert at[2].z < -2 and at[3].z < -2
    assert [world.get(u, mge.UnitOrders).moving for u in units] == [False, False, True, False]
