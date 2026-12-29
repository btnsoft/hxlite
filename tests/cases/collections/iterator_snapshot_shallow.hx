class Main {
    static function main() {
        var root = {x:1};
        var a:Dynamic = [root];
        var it = a.iterator();
        a[0] = {x:2};
        root.x = 4;
        a.push({x:6});
        Sys.println([it.next().x,it.hasNext(),it.next()]);
    }
}
