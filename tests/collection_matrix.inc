template<ctdb::sql::fixed_string SQL>void collection_contract(ctdb::database<C,8> const& db) {
    using Query=Q<SQL>;std::array<typename Query::workspace_type,8> work;
    auto const result=Query{}.execute(db.view(),[](auto const&){},work);
    std::print("[");string(SQL.view());std::print(",");string(result?"00000":sqlstate(result.error()));std::print(",[");
    bool first=true;
    if(result)require(Query{}.execute(db.view(),[&](auto const& row){
        if(!first){std::print(",");}first=false;std::print("[");bool field_first=true;
        template for(constexpr auto field:std::define_static_array(ctdb::detail::members<typename Query::result_type>())) {
            if(!field_first){std::print(",");}field_first=false;std::print("[");string(ctdb::sql::column_name_of(field));std::print(",");scalar(row.[:field:]);std::print("]");
        }
        std::print("]");
    },work));
    std::print("],[");bool type_first=true;
    if(result) {
        template for(constexpr auto field:std::define_static_array(ctdb::detail::members<typename Query::result_type>())) {
            if(!type_first){std::print(",");}type_first=false;std::print("[");string(ctdb::sql::column_name_of(field));std::print(",{}]",postgres_oid(std::meta::type_of(field)));
        }
    }
    std::println("]]");
}
template<ctdb::sql::fixed_string Pattern>void date_contracts(ctdb::database<C,8> const& db) {
    static constexpr auto SQL=ctdb::sql::detail::fixed<[] consteval {
        ctdb::sql::detail::text text;text.add("SELECT to_date($1::text,'");text.add(Pattern.view());text.add("') AS v");return text;
    }()>();
    using Query=Q<SQL>;
    for(std::string_view input:{"20100309","2024-2-9","2024/02/09","2024--02--09"," 2024-02-09 ","2024-02-09extra","2024-00-00","0000-01-01","2023-02-29","2024-02","2024","","2024029","2024a02b09","24-02-09","1-1-1","2024-99-99","9/2/24","2024-02-09","-2024-02-09","+2024-02-09"}) {
        auto const result=Query{}.execute(db.view(),{.p1=input},[](auto const&){});
        std::print("[");auto const sql=std::string("SELECT to_date('")+std::string(input)+"','"+std::string(Pattern.view())+"') AS v";string(sql);std::print(",");string(result?"00000":sqlstate(result.error()));std::print(",[");
        if(result)require(Query{}.execute(db.view(),{.p1=input},[](auto const& row){std::print("[[\"v\",");scalar(row.v);std::print("]]");}));
        std::println("],[{}]]",result?"[\"v\",1082]":"");
    }
}
void collection_matrix(ctdb::database<C,8> const& db) {
    collection_contract<R"sql(SELECT ARRAY[1,NULL,3] AS a,ARRAY[]::text[] AS b,NULL::int[] AS c)sql">(db);
    collection_contract<R"sql(SELECT ARRAY[1,2.5] AS a)sql">(db);
    collection_contract<R"sql(SELECT ARRAY['NULL','','a,b',NULL]::text AS v)sql">(db);
    collection_contract<R"sql(SELECT format('%s/%s/%s',VARIADIC ARRAY[true,NULL,false]::text[]) AS v)sql">(db);
    collection_contract<R"sql(SELECT format('%2$*1$s',VARIADIC ARRAY['5','é']) AS v)sql">(db);
    collection_contract<R"sql(SELECT concat(VARIADIC ARRAY['a',NULL,'b']) AS a,concat_ws('-',VARIADIC NULL::text[]) AS b,concat(VARIADIC NULL::text[]) AS c)sql">(db);
    collection_contract<R"sql(SELECT array_agg(v) AS a,string_agg(v,delimiter) AS s FROM t)sql">(db);
    collection_contract<R"sql(SELECT array_agg(v) FILTER(WHERE false) AS a,string_agg(v,delimiter) FILTER(WHERE false) AS s FROM t)sql">(db);
    collection_contract<R"sql(SELECT g,array_agg(v) AS a,string_agg(v,delimiter) AS s FROM t GROUP BY g ORDER BY g)sql">(db);
    collection_contract<R"sql(SELECT g,string_agg(v,concat(delimiter,'!')) AS s FROM t GROUP BY g ORDER BY g)sql">(db);
    collection_contract<R"sql(SELECT g,string_agg(v,delimiter) AS s,count(DISTINCT v) AS n FROM t GROUP BY g ORDER BY g)sql">(db);
    collection_contract<R"sql(WITH a AS (SELECT array_agg(id) AS ids FROM t) SELECT format('%s/%s',VARIADIC ids) AS v FROM a)sql">(db);
    collection_contract<R"sql(SELECT format(string_agg('%s',','),VARIADIC array_agg(id)) AS v FROM t)sql">(db);
    collection_contract<R"sql(SELECT format('%s',VARIADIC NULL::int[]))sql">(db);
    collection_contract<R"sql(SELECT array_agg(id) AS a,array_agg(id) AS b FROM t)sql">(db);
    collection_contract<R"sql(SELECT string_agg(v,'-') AS a,string_agg(v,':') AS b FROM t)sql">(db);
    collection_contract<R"sql(SELECT array_agg(v) AS a,string_agg(v,'-') AS b FROM t WHERE false)sql">(db);
    collection_contract<R"sql(SELECT array_agg(v) AS a,string_agg(v,'-') AS b FROM t WHERE id=2)sql">(db);
    collection_contract<"SELECT format('%s',VARIADIC coalesce(array_agg(id),ARRAY[99])) AS v FROM t WHERE false">(db);
    collection_contract<"SELECT coalesce(array_agg(v),ARRAY['empty']) AS a FROM t WHERE false">(db);
    collection_contract<"SELECT to_date(NULL,'YYYYMMDD') AS a,to_date('20100309',NULL) AS b,to_date(NULL,NULL) AS c">(db);
    collection_contract<"SELECT NULL::int[],CAST(NULL AS text[]),ARRAY[true,NULL],CAST(ARRAY[1,2] AS bigint[])">(db);
    collection_contract<"SELECT array_agg('x'::text) AS a">(db);
    date_contracts<"YYYY-MM-DD">(db);
    date_contracts<"YYYYMMDD">(db);
    date_contracts<"DD/MM/YYYY">(db);
    date_contracts<"yyyy-mm-dd">(db);
}
