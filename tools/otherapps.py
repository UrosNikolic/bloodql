"""A home folder of somebody who used other database apps before, for the checks that import from them."""

import json
import os
import sqlite3


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


def fill(home, port, password):
    """The first DBeaver connection and the service `clinic` lead to a real server at `port`."""
    here = {"host": "127.0.0.1", "port": str(port), "database": "postgres", "configurationType": "MANUAL"}
    connections = {
        "postgres-1": {"provider": "postgresql", "driver": "postgres-jdbc", "name": "Billing", "configuration": here},
        "postgres-2": {"provider": "postgresql", "driver": "postgres-jdbc", "name": "Billing production", "read-only": True, "configuration": {
            "host": "10.20.0.4", "port": "5432", "database": "billing", "configurationType": "MANUAL",
            "handlers": {"ssh_tunnel": {"type": "TUNNEL", "enabled": True, "properties": {"host": "bastion.example.com", "port": 22, "authType": "AGENT"}}}}},
        "oracle-1": {"provider": "oracle", "driver": "oracle_thin", "name": "Old warehouse", "configuration": {"host": "10.1.1.9", "port": "1521"}},
        "sqlite-1": {"provider": "sqlite", "driver": "sqlite_jdbc", "name": "Field notes", "configuration": {"database": f"{home}/notes.db", "url": f"jdbc:sqlite:{home}/notes.db"}},
    }
    for i in range(12):
        connections[f"mysql-{i}"] = {"provider": "mysql", "driver": "mysql8", "name": f"Shop {i + 1}", "configuration": {"host": f"shop-{i + 1}.example.com", "port": "3306", "database": "shop"}}
    put(f"{home}/.local/share/DBeaverData/workspace6/General/.dbeaver/data-sources.json", json.dumps({"folders": {}, "connections": connections}))
    put(f"{home}/.pg_service.conf", f"[clinic]\nhost=localhost\nport={port}\ndbname=postgres\nuser=postgres\npassword={password}\nsslmode=require\n")
    put(f"{home}/.pgpass", "*:*:*:me:anything\nreports.example.com:5432:reports:ana:a\\:b\n")
    put(f"{home}/code/shop/.env", "APP_NAME=Shop\nDB_CONNECTION=mysql\nDB_HOST=127.0.0.1\nDB_PORT=3306\nDB_DATABASE=shop\nDB_USERNAME=root\nDB_PASSWORD=\"it's here\"\n")
    jet = f"{home}/.config/JetBrains/DataGrip2026.3"
    put(f"{jet}/projects/default/.idea/dataSources.xml", """<project version="4"><component name="DataSourceManagerImpl" format="xml" multifile-model="true">
<data-source source="LOCAL" name="Ledger" uuid="U1"><driver-ref>clickhouse</driver-ref><jdbc-url>jdbc:clickhouse://ledger.example.com:8443/ledger</jdbc-url></data-source></component></project>""")
    put(f"{jet}/projects/default/.idea/dataSources.local.xml", """<project version="4"><component name="dataSourceStorageLocal">
<data-source name="Ledger" uuid="U1"><user-name>ana</user-name><ssh-properties><enabled>true</enabled><ssh-config-id>S1</ssh-config-id></ssh-properties></data-source></component></project>""")
    put(f"{jet}/options/sshConfigs.xml", """<application><component name="SshConfigs"><configs><sshConfig id="S1" host="hop.example.com" port="22" username="ana" keyPath="$USER_HOME$/.ssh/id"/></configs></component></application>""")
    put(f"{jet}/options/recentProjects.xml", """<application><component name="RecentProjectsManager"><option name="additionalInfo"><map><entry key="$USER_HOME$/code/clinic"><value/></entry></map></option></component></application>""")
    put(f"{home}/code/clinic/.idea/dataSources.xml", """<project><component name="DataSourceManagerImpl"><data-source name="Clinic notes" uuid="U2"><driver-ref>sqlite.xerial</driver-ref><jdbc-url>jdbc:sqlite:$PROJECT_DIR$/notes.sqlite</jdbc-url></data-source></component></project>""")
    put(f"{home}/.tableplus/settings/connections.json", json.dumps({"objects": [{"name": "Storefront", "db-driver": "MySQL", "db-host": "store.example.com", "db-port": "3306", "db-user": "ana", "db-name": "store", "use-ssh-tunnel": 0}]}))
    os.makedirs(f"{home}/.pgadmin", exist_ok=True)
    own = sqlite3.connect(f"{home}/.pgadmin/pgadmin4.db")
    own.executescript("""
        create table server (id integer primary key, user_id integer, name varchar(128), host varchar(128), port integer, maintenance_db varchar(64),
            username varchar(64), service varchar(1024), use_ssh_tunnel integer default 0, tunnel_host varchar(128), tunnel_port varchar(64),
            tunnel_username varchar(64), tunnel_identity_file varchar(64), connection_params text);
        insert into server (name, host, port, maintenance_db, username, connection_params) values ('Analytics', 'analytics.example.com', 5432, 'postgres', 'ana', '{"sslmode": "verify-full"}');
    """)
    own.commit()
    own.close()
