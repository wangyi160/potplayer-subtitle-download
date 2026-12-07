// PotPlayer subtitle-service client. Upstream addresses never enter the player.
string CatHelper = "@@HELPER_PATH@@";
string GetTitle() { HostExecuteProgram(CatHelper,"bootstrap"); return "字幕搜索服务"; }
string GetVersion() { return "1.0.3"; }
string GetDesc() { return "通过字幕搜索服务查找和下载外挂字幕。"; }
string Fetch(string command,int &out code) {
    code=0;JsonReader reader;JsonValue data;
    string raw=HostExecuteProgram(CatHelper,command);
    if(!reader.parse(raw,data))return "";
    code=data["code"].asInt();
    return code==200 ? HostBase64Dec(data["body"].asString()) : "";
}
string ServerCheck(string user,string password){
    int code;JsonReader reader;JsonValue data;
    if(reader.parse(Fetch("service-health",code),data) && data["service"].asString()=="subtitle-search")return "200 OK";
    return "无法连接字幕搜索服务";
}
string CatQuery(string title)
{
    if (title.findFirst("://") >= 0) {
        int query = title.findFirst("?");
        if (query >= 0) title = title.substr(0, query);
        int fragment = title.findFirst("#");
        if (fragment >= 0) title = title.substr(0, fragment);
    }
    title.replace("\\", "/");
    int slash = title.findLast("/");
    if (slash >= 0) title = title.substr(slash + 1);
    int dot = title.findLast(".");
    string mediaTypes = "|mkv|mp4|avi|mov|m4v|wmv|webm|ts|wav|mp3|flac|";
    if (dot >= 0 && mediaTypes.findFirst("|" + title.substr(dot + 1).MakeLower() + "|") >= 0)
        title = title.substr(0, dot);
    title = HostRegExpRemove(title, "^[a-zA-Z0-9.-]+\\.[a-zA-Z]{2,8}@");
    return title.Trim();
}

class CatStatus
{
    string ticket, query;
    bool start() {
        if (CatHelper.findFirst("@@") == 0) return false;
        JsonReader reader;JsonValue input;
        if(!reader.parse(HostExecuteProgram(CatHelper, "cat-search-begin"),input))return false;
        ticket = input["ticket"].asString();
        query = input["query"].asString().Trim();
        return !HostRegExpParse(ticket, "^([0-9]+ [0-9]+)$").empty();
    }
    void update(uint phase, uint count = 0, uint detail = 0) {
        if (!ticket.empty()) HostExecuteProgram(CatHelper, "cat-search-report " + ticket + " " +
            formatUInt(phase) + " " + formatUInt(count) + " " + formatUInt(detail));
    }
}
array<dictionary> SubtitleSearch(string MovieFileName,dictionary MovieMetaData) {
    array<dictionary> results;CatStatus status;
    if(!status.start())return results;
    string title=status.query;
    if(title.empty())MovieMetaData.get("title",title);
    string q=CatQuery(title.Trim().empty() ? MovieFileName : title);
    if(q.empty()){status.update(8);return results;}
    HostIncTimeOut(45000);
    int code;string body=Fetch("service-search "+status.ticket+" \""+HostBase64Enc(q)+"\"",code);
    JsonReader reader;JsonValue data;
    if(code!=200 || !reader.parse(body,data) || !data["items"].isArray()){
        status.update(6,0,code==200?1:(code>0?uint(code):0));return results;
    }
    string state=data["status"].asString();
    if(state=="empty"){status.update(4);return results;}
    if(state=="no_downloads"){status.update(5);return results;}
    if(state!="ok" && state!="partial"){status.update(6,0,1);return results;}
    JsonValue items=data["items"];
    for(uint i=0;i<items.size();i++){
        JsonValue item=items[i];string id=item["id"].asString(),title=item["title"].asString(),lang=item["lang"].asString();
        if(id.empty() || title.empty() || lang.empty())continue;
        dictionary row;row["id"]=id;row["title"]=title;row["lang"]=lang;row["format"]="srt";
        row["fileName"]=title+"."+lang+".srt";
        row["language"]=lang=="zh-CN"?"简体中文":(lang=="zh-TW"?"繁体中文":lang);
        results.insertLast(row);
    }
    status.update(state=="partial"?7:3,results.size(),data["failed"].asInt());
    return results;
}
string SubtitleDownload(string id) {
    if(id.empty() || HostRegExpParse(id,"^([A-Za-z0-9_-]+)$").empty())return "";
    // The dialog prepares the checked subtitles before invoking the native action.
    // This call reads only that batch's temporary result, never the network.
    int code;
    return Fetch("service-download-cached "+id,code);
}
