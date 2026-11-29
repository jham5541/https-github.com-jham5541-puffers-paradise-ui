import Fastify from "fastify";
import { economyRoutes } from "./routes/economy.js";
import { characterRoutes } from "./routes/characters.js";
import { orgRoutes } from "./routes/orgs.js";
import { propertyRoutes } from "./routes/property.js";
import { mapRoutes } from "./routes/map.js";
import { islandRoutes, seedIslandLots } from "./routes/islands.js";

const app = Fastify({ logger: true });

app.get("/healthz", async () => ({ ok: true, service: "puffersclub-backend" }));

await app.register(characterRoutes, { prefix: "/v1/characters" });
await app.register(economyRoutes, { prefix: "/v1/economy" });
await app.register(orgRoutes, { prefix: "/v1/orgs" });
await app.register(propertyRoutes, { prefix: "/v1/property" });
await app.register(mapRoutes, { prefix: "/v1/map" });
await app.register(islandRoutes, { prefix: "/v1/islands" });

// Island lots: add any new ones from the game data (existing owners are kept).
try {
  app.log.info({ inserted: await seedIslandLots() }, "island lots seeded");
} catch (err) {
  app.log.warn({ err }, "island lots not seeded (set ISLAND_DATA_DIR to game/Content/Data/World/Islands)");
}

const port = Number(process.env.PORT ?? 8080);
await app.listen({ port, host: "0.0.0.0" });
