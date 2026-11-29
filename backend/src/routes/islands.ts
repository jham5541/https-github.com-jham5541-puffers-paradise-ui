import type { FastifyInstance } from "fastify";
import { readFile } from "node:fs/promises";
import path from "node:path";
import { z } from "zod";
import { pool, withTransaction } from "../db.js";

// Island land market: the 5 ocean islands and the Puff Keys chain. One shared market for every online player.
// Lot data comes from the game repo (game/Content/Data/World/Islands, made by Scripts/world/make_islands.py);
// ownership lives here. Prices are Puff Cash, the in-game money (no real money, and Puffer Coins aren't used).

const DATA_DIR = process.env.ISLAND_DATA_DIR ?? path.resolve(process.cwd(), "../game/Content/Data/World/Islands");

type LotFile = {
  lots: Array<{
    lotId: string; islandId: string; cell: [number, number]; size: [number, number]; cls: string;
    waterfront: boolean; town: boolean; price: number; uses: string[];
  }>;
};

let islandsCache: any = null;
async function islandsDoc() {
  if (!islandsCache) islandsCache = JSON.parse(await readFile(path.join(DATA_DIR, "Islands.json"), "utf8"));
  return islandsCache;
}

/** Insert any lots the table doesn't have yet. Owners and prices of existing rows are left alone. */
export async function seedIslandLots(): Promise<number> {
  const file: LotFile = JSON.parse(await readFile(path.join(DATA_DIR, "IslandLots.json"), "utf8"));
  let inserted = 0;
  for (let i = 0; i < file.lots.length; i += 500) {
    const batch = file.lots.slice(i, i + 500);
    const values: unknown[] = [];
    const rows = batch.map((l, n) => {
      const b = n * 11;
      values.push(l.lotId, l.islandId, l.cell[0], l.cell[1], l.size[0], l.size[1], l.cls, l.waterfront, l.town,
        Math.round(l.price * 100), JSON.stringify(l.uses));
      return `($${b + 1},$${b + 2},$${b + 3},$${b + 4},$${b + 5},$${b + 6},$${b + 7},$${b + 8},$${b + 9},$${b + 10},$${b + 11})`;
    });
    const { rowCount } = await pool.query(
      `INSERT INTO land_lots (lot_id, island_id, cell_x, cell_y, width_cells, height_cells, lot_class, waterfront, town,
         list_price_cents, allowed_uses)
       VALUES ${rows.join(",")} ON CONFLICT DO NOTHING`, values);
    inserted += rowCount ?? 0;
  }
  return inserted;
}

const bool = z.enum(["true", "false", "1", "0"]).transform((v) => v === "true" || v === "1");
const LotQuery = z.object({
  available: bool.default("false"),
  waterfront: bool.optional(),
  minCells: z.coerce.number().int().min(1).default(1),
  limit: z.coerce.number().int().min(1).max(3000).default(500),
});

const Purchase = z.object({ buyerCharacterId: z.string().uuid() });

function lotJson(r: any) {
  return {
    lotId: r.lot_id, islandId: r.island_id, cell: [r.cell_x, r.cell_y], size: [r.width_cells, r.height_cells],
    cells: r.width_cells * r.height_cells, cls: r.lot_class, waterfront: r.waterfront, town: r.town,
    priceCents: Number(r.list_price_cents), uses: r.allowed_uses, ownerCharacterId: r.owner_character ?? null,
  };
}

export async function islandRoutes(app: FastifyInstance) {
  // Islands with live sold/available counts.
  app.get("/", async () => {
    const doc = await islandsDoc();
    const { rows } = await pool.query(
      `SELECT island_id, count(*)::int AS total, count(owner_character)::int AS sold FROM land_lots GROUP BY island_id`);
    const counts = new Map<string, { total: number; sold: number }>(rows.map((r) => [r.island_id, r]));
    return {
      islands: doc.islands.map((i: any) => {
        const c = counts.get(i.id);
        return {
          id: i.id, name: i.name, size: i.size, county: i.county, areaKm2: i.areaKm2, centerMapM: i.centerMapM,
          access: i.access, notes: i.notes, lots: i.lots,
          sold: c?.sold ?? 0, available: (c?.total ?? i.lots.count) - (c?.sold ?? 0),
        };
      }),
      bridges: doc.bridges, ferries: doc.ferries,
    };
  });

  app.get("/:islandId/lots", async (req) => {
    const { islandId } = z.object({ islandId: z.string().min(1).max(40) }).parse(req.params);
    const q = LotQuery.parse(req.query);
    const { rows } = await pool.query(
      `SELECT * FROM land_lots
       WHERE island_id = $1 AND ($2::boolean = false OR owner_character IS NULL)
         AND ($3::boolean IS NULL OR waterfront = $3) AND width_cells * height_cells >= $4
       ORDER BY cell_y, cell_x LIMIT $5`,
      [islandId, q.available, q.waterfront ?? null, q.minCells, q.limit]);
    return { lots: rows.map(lotJson) };
  });

  app.get("/lots/:lotId", async (req, reply) => {
    const { lotId } = z.object({ lotId: z.string().min(1).max(80) }).parse(req.params);
    const { rows } = await pool.query(`SELECT * FROM land_lots WHERE lot_id = $1`, [lotId]);
    if (rows.length === 0) return reply.code(404).send({ error: "lot_not_found" });
    return lotJson(rows[0]);
  });

  // Buy an island lot: claim (only if unowned) + wallet debit + ledger row, in one transaction.
  // Two players racing for the same lot: the second gets 409 lot_taken and keeps their money.
  app.post("/lots/:lotId/purchase", async (req, reply) => {
    const { lotId } = z.object({ lotId: z.string().min(1).max(80) }).parse(req.params);
    const body = Purchase.parse(req.body);
    try {
      const lot = await withTransaction(async (tx) => {
        const { rows } = await tx.query(
          `UPDATE land_lots SET owner_character = $2, purchased_at = now()
           WHERE lot_id = $1 AND owner_character IS NULL RETURNING *`, [lotId, body.buyerCharacterId]);
        if (rows.length === 0) {
          const exists = await tx.query(`SELECT 1 FROM land_lots WHERE lot_id = $1`, [lotId]);
          throw new Error(exists.rowCount ? "lot_taken" : "lot_not_found");
        }
        const price = Number(rows[0].list_price_cents);
        const { rowCount } = await tx.query(
          `UPDATE wallets SET balance_cents = balance_cents - $1 WHERE character_id = $2 AND balance_cents >= $1`,
          [price, body.buyerCharacterId]);
        if (rowCount === 0) throw new Error("insufficient_funds");
        await tx.query(
          `INSERT INTO transactions (kind, debit_wallet, credit_wallet, amount_cents, context)
           VALUES ('island_lot_purchase', $1, NULL, $2, $3)`,
          [body.buyerCharacterId, price, JSON.stringify({ lotId })]);
        return rows[0];
      });
      return reply.code(201).send(lotJson(lot));
    } catch (err) {
      const msg = err instanceof Error ? err.message : "";
      if (msg === "lot_taken" || msg === "insufficient_funds") return reply.code(409).send({ error: msg });
      if (msg === "lot_not_found") return reply.code(404).send({ error: msg });
      throw err;
    }
  });
}
