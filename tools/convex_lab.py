"""A Convex project for the tests, with every type and every kind of index, functions, a component, files and jobs.

The code that Convex runs is written here by hand and goes straight to the server, so neither Node nor the Convex
command line is needed. `python3 tools/convex_lab.py` fills the server on this computer."""
import base64, http.client, json, math, os, struct, sys, time, urllib.parse

def whole(n): return {"$integer": base64.b64encode(struct.pack("<q", n)).decode()}
def real(x): return {"$float": base64.b64encode(struct.pack("<d", x)).decode()}
def raw(b): return {"$bytes": base64.b64encode(b).decode()}

class Refused(Exception): pass

class Convex:
    def __init__(self, url, key):
        self.url, self.key = urllib.parse.urlsplit(url), key
        self.line = None
    def send(self, how, path, body=None, headers=None):
        """One request. The line stays open, and a line that died while it was idle is opened again."""
        for last in (False, True):
            fresh = self.line is None
            if fresh: self.line = (http.client.HTTPSConnection if self.url.scheme == "https" else http.client.HTTPConnection)(self.url.hostname, self.url.port, timeout=60)
            try:
                data = body if body is None or isinstance(body, bytes) else json.dumps(body).encode()
                self.line.request(how, path, data, {"Authorization": "Convex " + self.key, "Content-Type": "application/json", "Convex-Client": "bloodql-test", **(headers or {})})
                got = self.line.getresponse()
                return got.status, got.read()
            except (http.client.RemoteDisconnected, ConnectionResetError, BrokenPipeError):
                self.line = None
                if last or fresh: raise
    def post(self, path, body):
        for tries in range(30):
            code, said = self.send("POST", path, body)
            # With these answers nothing was written, so the same request may go again.
            if code not in (429, 503) or not any(c in said for c in (b'"TooManyWrites"', b'"TooManyConcurrentRequests"', b'"RateLimited"')): break
            time.sleep(1)
        if code >= 300 and code != 560: raise Refused(f"{path} {code} {said[:600].decode(errors='replace')}")
        return json.loads(said) if said else None
    def call(self, path, args=None, kind="query", component=None):
        ask = {"path": path, "args": args or {}, "format": "convex_encoded_json"}
        if component: kind, ask["componentPath"] = "function", component
        got = self.post("/api/" + kind, ask)
        if got["status"] != "success": raise Refused(f"{path} {got.get('errorData') or got['errorMessage']}")
        if isinstance(got["value"], dict) and got["value"].get("success") is False: raise Refused(f"{path} {got['value']['error']}")
        return got["value"]
    def system(self, path, args=None, kind="query"): return self.call("_system/" + path, args, kind)
    def tables(self): return sorted(t["name"] for t in self.system("cli/tables", {"paginationOpts": {"numItems": 1000, "cursor": None}})["page"])
    def add(self, table, documents, component=None):
        for i in range(0, len(documents), 1000): self.system("frontend/addDocument", {"table": table, "documents": documents[i:i + 1000], "componentId": component}, "mutation")
    def page(self, table, n=1000, cursor=None, component=None, **filters):
        said = base64.b64encode(json.dumps({"clauses": [], "order": "asc", **filters}).encode()).decode()
        return self.system("frontend/paginatedTableDocuments", {"table": table, "filters": said, "paginationOpts": {"numItems": n, "cursor": cursor}, "componentId": component})
    def drop(self, names, component=None): return self.post("/api/delete_tables", {"tableNames": names, "componentId": component})
    def push(self, app, components):
        """Puts code and schema on the server, the three steps that the command line of Convex takes."""
        ask = {"adminKey": self.key, "dryRun": False, "functions": "convex/", "appDefinition": app, "componentDefinitions": components, "nodeDependencies": []}
        start = self.post("/api/deploy2/start_push", ask)
        while True:
            state = self.post("/api/deploy2/wait_for_schema", {"adminKey": self.key, "schemaChange": start["schemaChange"], "timeoutMs": 10000, "dryRun": False})
            if state["type"] == "complete": break
            if state["type"] != "inProgress": raise Refused(json.dumps(state)[:600])
        return self.post("/api/deploy2/finish_push", {"adminKey": self.key, "startPush": start, "dryRun": False, "message": None})

# ---- the schema, in the form that Convex keeps it

def kind(name): return {"type": name}
ANY, TEXT, NUMBER, WHOLE, YES, BYTES, NULL = (kind(k) for k in ("any", "string", "number", "bigint", "boolean", "bytes", "null"))
def ref(table): return {"type": "id", "tableName": table}
def exactly(value): return {"type": "literal", "value": value}
def one_of(*all): return {"type": "union", "value": list(all)}
def many(of): return {"type": "array", "value": of}
def pairs(keys, of): return {"type": "record", "keys": keys, "values": {"fieldType": of, "optional": False}}
def thing(**fields): return {"type": "object", "value": {k.rstrip("?_"): {"fieldType": v, "optional": k.endswith("_")} for k, v in fields.items()}}

def table(name, document, indexes=(), staged=(), search=(), vector=()):
    return {"tableName": name, "indexes": [{"indexDescriptor": n, "fields": list(f)} for n, f in indexes], "stagedDbIndexes": [{"indexDescriptor": n, "fields": list(f)} for n, f in staged],
        "searchIndexes": [{"indexDescriptor": n, "searchField": f, "filterFields": list(by)} for n, f, by in search], "stagedSearchIndexes": [],
        "vectorIndexes": [{"indexDescriptor": n, "vectorField": f, "dimensions": d, "filterFields": list(by)} for n, f, d, by in vector], "stagedVectorIndexes": [], "documentType": document}

STATUS = one_of(exactly("new"), exactly("paid"), exactly("shipped"))
SCHEMA = [
    table("customers", thing(name=TEXT, email=TEXT, city_=TEXT, points_=WHOLE, vip=YES, address_=thing(street=TEXT, zip_=TEXT)), [("by_email", ["email"]), ("by_city", ["city", "name"])], search=[("search_name", "name", ["city"])]),
    # A name with an end of its own, since `_` at the end means optional above.
    table("products", thing(name=TEXT, price=NUMBER, tags=many(TEXT), photo_=ref("_storage"), stock=WHOLE, taste_=many(NUMBER)), [("by_price", ["price"])], vector=[("by_taste", "taste", 4, [])]),
    table("orders", thing(customer=ref("customers"), products=many(ref("products")), status=STATUS, total=NUMBER, note_=one_of(TEXT, NULL), placed=NUMBER, rating_=one_of(exactly(1), exactly(2), exactly(3))),
        [("by_customer", ["customer", "placed"]), ("by_status", ["status"]), ("by_status_placed", ["status", "placed"])], staged=[("by_total", ["total"])]),
    table("everything", thing(what=TEXT, nothing_=NULL, whole_=WHOLE, real_=NUMBER, yes_=YES, text_=TEXT, raw_=BYTES, list_=many(ANY), object_=thing(a=NUMBER, b_=many(WHOLE)), record_=pairs(TEXT, NUMBER), any_=ANY, whole_literal_=exactly(whole(7)), either_=one_of(TEXT, NUMBER, WHOLE), link_=ref("everything"))),
    # Two shapes in one table.
    table("events", one_of(thing(kind=exactly("login"), who=ref("customers")), thing(kind=exactly("sale"), order=ref("orders"), amount=NUMBER, items_=many(thing(product=ref("products"), amount=NUMBER)), about_=one_of(ref("customers"), ref("orders")), by_=thing(who=ref("customers")), seen_=pairs(ref("customers"), YES))), [("by_kind", ["kind"])]),
]

# ---- the code

HEAD = """const call = async (op, args) => JSON.parse(await Convex.asyncSyscall(op, JSON.stringify(args)));
const make = (kind, run, args, open = true, returns) => Object.assign(() => { throw new Error('not directly') }, { isConvexFunction: true, ['is' + kind]: true, [open ? 'isPublic' : 'isInternal']: true,
  [kind === 'Action' ? 'invokeAction' : 'invoke' + kind]: async (...all) => JSON.stringify((await run(JSON.parse(all[kind === 'Action' ? 1 : 0])[0] ?? {})) ?? null), exportArgs: () => JSON.stringify(args ?? { type: 'any' }), exportReturns: () => JSON.stringify(returns ?? null) });
const rows = async (table, range, most) => (await call('1.0/queryPage', { query: { source: { type: 'FullTableScan', tableName: table, order: 'asc' }, operators: range.map((r) => ({ filter: { $eq: [{ $field: r.fieldPath }, { $literal: r.value }] } })) }, cursor: null, pageSize: most, version: '1.0.0' })).page;
"""
SHOP = HEAD + """
export const hello = make('Query', async ({ name }) => 'Hello ' + name, { type: 'object', value: { name: { fieldType: { type: 'string' }, optional: false } } });
export const whoami = make('Query', async () => JSON.parse(await Convex.asyncSyscall('1.0/getUserIdentity', '{}')));
export const secret = make('Query', async () => 'only inside', undefined, false);
export const wrong = make('Query', async () => { throw new Error('This one always fails') });
export const rename = make('Mutation', async ({ id, name }) => { await call('1.0/shallowMerge', { id, value: { name } }); return null },
  { type: 'object', value: { id: { fieldType: { type: 'id', tableName: 'customers' }, optional: false }, name: { fieldType: { type: 'string' }, optional: false } } });
export const later = make('Mutation', async ({ ms, name }) => await call('1.0/schedule', { name: 'shop:rename', ts: Date.now() / 1000 + ms / 1000, args: { id: name, name: 'x' }, version: '1.0.0' }));
export const wait = make('Action', async ({ ms }) => { await new Promise((r) => setTimeout(r, ms)); return 'waited' });
export const list = make('Query', async ({ city }) => { console.log('looking in', city ?? 'every city'); return await rows('customers', city === undefined ? [] : [{ type: 'Eq', fieldPath: 'city', value: city }], 20) },
  { type: 'object', value: { city: { fieldType: { type: 'string' }, optional: true } } });
export const page = make('Query', async ({ paginationOpts }) => await call('1.0/queryPage', { query: { source: { type: 'FullTableScan', tableName: 'products', order: 'asc' }, operators: [] }, cursor: paginationOpts.cursor, pageSize: paginationOpts.numItems, version: '1.0.0' }));
export const typed = make('Query', async (args) => args, { type: 'object', value: { whole: { fieldType: { type: 'bigint' }, optional: false }, raw: { fieldType: { type: 'bytes' }, optional: true }, status: { fieldType: { type: 'union', value: [{ type: 'literal', value: 'new' }, { type: 'literal', value: 'paid' }] }, optional: true }, sizes: { fieldType: { type: 'array', value: { type: 'bigint' } }, optional: true } } },
  true, { type: 'object', value: { whole: { fieldType: { type: 'bigint' }, optional: false } } });
export const mixed = make('Query', async () => [1, 'two', null, [3], { four: 4 }]);
export const nothing = make('Query', async () => []);
"""
CLEAN = HEAD + "export default make('Mutation', async () => 'clean', undefined, false);\n"
CRONS = "export default { isCrons: true, export: () => " + json.dumps(json.dumps({name: {"name": "admin/clean:default", "args": args, "schedule": schedule} for name, args, schedule in [
    ("every ten minutes", [{}], {"type": "interval", "minutes": 10}), ("each hour", [{}], {"type": "hourly", "minuteUTC": 5}), ("each day", [{"what": "old"}], {"type": "daily", "hourUTC": 7, "minuteUTC": 30}),
    ("mondays", [{}], {"type": "weekly", "dayOfWeek": "monday", "hourUTC": 9, "minuteUTC": 0}), ("first of the month", [{}], {"type": "monthly", "day": 1, "hourUTC": 0, "minuteUTC": 0}), ("by its own rule", [{}], {"type": "cron", "cron": "15 3 * * 1-5"})]})) + " };"
HTTP = "const act = Object.assign(() => {}, { isHttp: true, isRegistered: true, invokeHttpAction: () => {} }); export default { isRouter: true, getRoutes: () => [['/hook', 'POST', act], ['/files/*', 'GET', act]], runRequest: async () => { throw new Error('nobody calls this') } };"
INSIDE = HEAD + "export const add = make('Mutation', async ({ name }) => await call('1.0/insert', { table: 'customers', value: { label: name } }));\nexport const labels = make('Query', async () => await rows('customers', [], 100));\nexport const soon = make('Mutation', async ({ ms, name }) => await call('1.0/schedule', { name: 'index:add', ts: Date.now() / 1000 + ms / 1000, args: { name }, version: '1.0.0' }));\n"
BOX = "export default { export: () => ({ name: 'counter', definitionType: { type: 'childComponent', name: 'counter', args: [] }, childComponents: [], httpMounts: {}, exports: { type: 'branch', branch: [] } }) };"
APP = "export default { export: () => ({ definitionType: { type: 'app' }, childComponents: [{ name: 'counter', path: 'counter', env: [], args: [] }], httpMounts: {}, exports: { type: 'branch', branch: [] } }) };"

def module(path, source): return {"path": path, "source": source, "environment": "isolate"}
def schema(tables, checked=True): return module("schema.js", "export default { isSchema: true, export: () => " + json.dumps(json.dumps({"tables": tables, "schemaValidation": checked})) + " };")

def project(tables=SCHEMA, checked=True, component=True):
    app = {"definition": module("convex.config.js", APP) if component else None, "dependencies": ["counter"] if component else [], "schema": schema(tables, checked) if tables is not None else None,
        "changedModules": [module("shop.js", SHOP), module("admin/clean.js", CLEAN), module("crons.js", CRONS), module("http.js", HTTP)], "unchangedModuleHashes": [], "udfServerVersion": "1.52.0"}
    counter = {"definitionPath": "counter", "definition": module("convex.config.js", BOX), "dependencies": [], "schema": schema([table("counts", thing(name=TEXT, value=WHOLE), [("by_name", ["name"])]), table("customers", thing(label=TEXT))]), "functions": [module("index.js", INSIDE)], "udfServerVersion": "1.52.0"}
    return app, [counter] if component else []

if __name__ == "__main__":
    home = os.environ.get("BLOODQL_CONVEX_LAB", os.path.expanduser("~/.cache/bloodql-scratch/convex"))
    c = Convex("http://127.0.0.1:56321", open(home + "/admin_key.txt").read().strip())
    print(json.dumps(c.push(*project()))[:300])
    print(c.tables())
    print(c.system("frontend/getSchemas", {"componentId": None})["active"][:1500])
