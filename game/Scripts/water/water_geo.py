"""Puffington's water, as shapes in plan kilometers (x east, y south, 22 x 16 km box).

The land, lakes and river are the same geometry as Scripts/map/world_geo.py (the world map and WorldLayout.json),
copied here so this folder runs on its own. Ponds are new: small ones spread over the outskirts so every county
has fresh water to swim in. Move or add ponds here, then run make_water_bodies.py.
"""
from shapely.geometry import Polygon, Point, LineString, box
from shapely.ops import unary_union
from shapely.affinity import scale

W, H = 22, 16

main0 = Polygon([(0,0),(15.6,0),(16.3,1.2),(15.7,2.4),(16.9,3.4),(16.5,4.6),(15.3,5.0),(14.3,5.4),(14.1,6.3),(15.1,6.9),
                 (16.7,7.0),(17.3,8.2),(16.9,9.6),(17.5,10.8),(16.6,12.0),(15.4,13.2),(14.2,14.4),(12.0,14.6),(10.1,15.1),
                 (8.1,14.8),(6.6,15.4),(4.6,15.0),(2.6,15.5),(0,15.2)])
bay = scale(Point(14.6,0.2).buffer(1.6, resolution=16), 1.3, 1.0)
main = main0.difference(bay)
harbor_island = Point(17.9,5.7).buffer(0.55, resolution=8)
palm_key = scale(Point(19.6,10.0).buffer(1.0, resolution=12), 1.5, 0.9)

# Solid land (lakes, river and ponds not cut out): the ocean is everything outside it.
land_solid = unary_union([main, harbor_island, palm_key])

hills_reservoir = scale(Point(5.6,2.4).buffer(0.9, resolution=12), 1.4, 0.8)
ranch_lake = scale(Point(2.2,10.2).buffer(0.5, resolution=12), 1.3, 0.9)

# River centerline, north (inland, top edge of the map) to its mouth on the South Channel.
river_line = [(9.6,0),(9.5,1.4),(9.0,2.8),(8.4,4.0),(7.6,5.2),(7.3,6.6),(7.5,8.0),(7.2,9.6),(7.0,11.0),(7.4,12.6),(7.3,15.0)]
river_half_width_km = 0.13

# Ponds: (id, name, x km, y km, radius m). Placed on outskirts land, clear of the river, lakes and downtown.
PONDS = [
    ("CabinWoodsPond",   "Cabin Woods Pond",        4.20, 1.15, 60),
    ("HillsEstatesPond", "Hills Estates Pond",      12.10, 2.10, 40),
    ("UniversityPond",   "University Quad Pond",    11.30, 5.35, 35),
    ("DesertOasis",      "Desert Oasis",            3.60, 6.00, 50),
    ("OldTownPond",      "Old Town Mill Pond",      4.10, 9.20, 45),
    ("RanchStockPond",   "Ranch Stock Pond",        0.90, 9.00, 35),
    ("SouthsideParkPond","Southside Park Pond",     6.00, 13.00, 55),
    ("FoothillsPond",    "Heights Foothills Pond",  13.20, 4.50, 40),
    ("PalmKeyLagoon",    "Palm Key Lagoon",         20.55, 10.30, 70),
]
