@:dce class Subject {
    public function new() {}
    public function deadIf() return 1;
    public function deadLoop() return 2;
    public function deadAnd() return true;
    public function deadOr() return false;
    public function deadCase() return 3;
    public function live() return 4;
    public function once() return 5;
}

class Main {
    static function main() {
        var s = new Subject();
        if (1 > 2) Sys.println(s.deadIf());
        while (false) s.deadLoop();
        Sys.println(false && s.deadAnd());
        Sys.println(true || s.deadOr());
        Sys.println(true ? s.live() : s.deadIf());
        do Sys.println(s.once()) while (false);
        switch (1) {
            case 1: Sys.println(s.live());
            default: Sys.println(s.deadCase());
        }
        var fields = Type.getInstanceFields(Subject);
        fields.sort(Reflect.compare);
        Sys.println(fields);
    }
}
