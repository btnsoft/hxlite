interface PublicApi {
    function inherited():Int;
    function other():Int;
}

@:dce interface InternalApi {
    function used():Int;
    function unused():Int;
}

@:dce class Base {
    public function new() {}
    public function inherited() return 1;
}

@:dce class Subject extends Base implements PublicApi implements InternalApi {
    public function other() return 2;
    public function used() return 3;
    public function unused() return 4;
}

class Main {
    static function main() {
        var api:InternalApi = new Subject();
        Sys.println(api.used());
        var fields = Type.getInstanceFields(Subject);
        fields.sort(Reflect.compare);
        Sys.println(fields);
    }
}
