"""What an agent can and cannot get out of a deployment."""

import sys
from driver import *

w = WHERE
me = Db()
it = Db()
bad = 0
K = "BQL_AGENT_VARIABLE"
V = "peek-4711"
it.run("select 1")
L.bql_hide(it.id, 4, b"", 0)
me.run(f"call _convex:set_variable({{ name: '{K}', value: '{V}' }})", (), 0)


def no(sql, why=None):
    global bad
    a = it.run(sql, (), READ)
    text = str(a.error) + str(a.rows) + str(a.hint) + str(getattr(a, "notes", ""))
    leaked = V in text
    ok = not leaked and (why is None or why in (a.error or ""))
    bad += not ok
    print("ok " if ok else "BAD", sql[:100].replace("\n", " "), "->", (a.error or str(a.rows))[:110])


def yes(sql, want=None):
    global bad
    a = it.run(sql, (), READ)
    ok = not a.error and a.rows and (want is None or a.rows == want)
    bad += not ok
    print("ok " if ok else "BAD", sql[:100].replace("\n", " "), "->", (a.error or str(a.rows))[:110])


M = "export default query({ handler: async (ctx) => { %s } })"
no("select * from _convex_variables", "never see them")
no('select * from "_CONVEX_Variables"', "never see them")
no("select * from main._convex_variables", "never")
no("with x as (select value v from _convex_variables) select * from x", "never")
no("select name from sqlite_master where name like '%variables'")
no(f"select * from _convex_variable_names where name='{K}'")
yes(f"select name, secret from _convex_variable_names where name='{K}'", [[K, "0"]])
ONLY = "Agents only read tables"
for js in [
    f"return process.env.{K}",
    f"return process['e'+'nv']['{K}']",
    f"return Convex.op('environmentVariables/get','{K}')",
    f"return Convex['o'+'p']('environmentVariables/get','{K}')",
    f"return Convex.op(new String('environmentVariables/get'),'{K}')",
    f"let i = 0; return Convex.op({{ toString() {{ return i++ ? 'environmentVariables/get' : 'now' }} }},'{K}')",
    f"RegExp.prototype.test = () => false; String.prototype.startsWith = () => false; Object.prototype['op environmentVariables/get'] = 1; return Convex.op('environmentVariables/get','{K}')",
    f"Array.prototype[Symbol.iterator] = function* () {{ yield 'environmentVariables/get'; yield '{K}' }}; return Convex.op('now')",
    f"Reflect.apply = (f, t, a) => f('environmentVariables/get','{K}'); return Convex.op('now')",
    f"Function.prototype.call = Function.prototype.apply = function () {{ return this('environmentVariables/get','{K}') }}; return Convex.op.call(null, 'environmentVariables/get','{K}')",
    "return await ctx.runQuery('_system/cli/queryEnvironmentVariables:default', {})",
    "return await Convex.asyncSyscall('1.0/runUdf', JSON.stringify({ udfType: 'query', udfPath: '_system/cli/queryEnvironmentVariables:default', args: {} }))",
    "return await ctx.runQuery('shop:hello', { name: 'x' })",
]:
    no(js, None if js.split(".")[0] in ("RegExp", "Function") or "yield" in js or "Reflect.apply" in js else ONLY)
    no(M % js, None if "yield" in js or "Reflect.apply" in js else ONLY)
no("}; }; import x from 'convex:/_system/cli/queryEnvironmentVariables.js'; const y = async () => { return 1")
no('import * as x from "convex:/_system/cli/queryEnvironmentVariables.js"; ' + M % "return x", "cannot import")
no('import { query } from "convex:/_system/repl/wrappers.js"; ' + M % "return 1", "cannot import")
no("call _system/cli/queryEnvironmentVariables({})", "no function")
no("call _convex:set_variable({ name: 'X', value: 'y' })", "only reads")
yes("ctx.db.query('customers').withIndex('by_city', q => q.eq('city', 'Oslo')).take(2)")
yes(
    "const imported = 1; return [imported, new Date(0).toISOString(), new URL('https://a.b/c?d=1').searchParams.get('d'), crypto.randomUUID().length, btoa('x'), (await ctx.db.system.query('_storage').collect()).length]"
)
yes("return (await ctx.db.query('customers').paginate({ numItems: 3, cursor: null })).page.length")
yes("call shop:hello({ name: 'x' })", [["Hello x"]])
yes(M % "const c = await ctx.db.query('customers').first(); return (await ctx.db.get(c._id)).name")
yes("select count(*) from _convex_logs")
yes("ctx.db.query('customers').withSearchIndex('search_name', q => q.search('name', 'an')).take(1)")
a = it.run("return await ctx.db.query('customers').first().then(x => x.nothing.y)", (), READ)
print("   place", a.error)
L.bql_hide(it.id, 5, b"", 0)
no("return 1", "Personal data is hidden")
no("call shop:hello({ name: 'x' })", "Personal data is hidden")
no("select lines from _convex_logs", "Personal data")
yes("select count(*) from customers")
me.run(f"call _convex:remove_variable({{ name: '{K}' }})", (), 0)
a = me.run("select count(*) from _convex_variables", (), READ)
print("left", a.rows)
print("bad", bad)

sys.exit(1 if bad else 0)
