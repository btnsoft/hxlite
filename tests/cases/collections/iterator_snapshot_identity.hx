class Main {
    static function main() {
        var key = {id:1};
        var m = new haxe.ds.ObjectMap<{id:Int},Int>();
        m.set(key,17);
        var i=m.iterator();
        var k=m.keys();
        m.remove(key);
        Sys.println([k.next() == key,i.next(),i.hasNext(),i.next(),k.next()]);
    }
}
