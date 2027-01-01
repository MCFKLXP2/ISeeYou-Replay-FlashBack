package cn.xor7.icu.inventory;

import com.google.gson.*;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.logging.*;
import java.util.zip.*;
import org.bukkit.Bukkit;
import org.bukkit.configuration.file.YamlConfiguration;
import net.minecraft.network.RegistryFriendlyByteBuf;
import net.minecraft.network.protocol.game.GameProtocols;
import net.minecraft.server.MinecraftServer;

/** Leaves is always the journal writer. Conversion starts only after its serial writer has closed the ZIP. */
final class ReplayFormats {
    record Settings(String format,Path converter,boolean commands,boolean chests,Set<String> secret,boolean recover,Path home) {}
    volatile Settings settings;
    private final ICUInventory plugin;
    private final Logger log;
    private final int protocol;
    private final Path primary;
    private final Set<Path> live=ConcurrentHashMap.newKeySet();
    private final ExecutorService worker=Executors.newSingleThreadExecutor(r->{
        Thread t=new Thread(r,"ICUInventory-format"); t.setDaemon(true); return t;
    });
    ReplayFormats(ICUInventory plugin,int protocol) {
        this.plugin=plugin; this.protocol=protocol; log=plugin.getLogger(); primary=abs(plugin.getDataFolder().toPath());
    }
    private static Path abs(Path p) { return p.toAbsolutePath().normalize(); }
    Settings readSettings() {
        try {
            Path previous=primary.resolveSibling("ICUInventory");
            Path home=Files.notExists(primary.resolve("settings.yml")) && regular(previous.resolve("settings.yml")) ? previous : primary;
            Path file=home.resolve("settings.yml");
            if (settings==null && Files.notExists(file)) plugin.saveResource("settings.yml",false);
            if (!regular(file)) throw new IOException("File not found: "+file);
            YamlConfiguration y=new YamlConfiguration(); y.load(file.toFile());
            for (String key : List.of("record-commands","eternal-chest","recover-tmp"))
                if (y.contains(key) && !y.isBoolean(key)) throw new IOException(key+" must be true/false");
            for (String key : List.of("format","converter"))
                if (y.contains(key) && (!y.isString(key) || y.getString(key).isBlank())) throw new IOException(key+" must be a non-empty string");
            String fmt=y.getString("format","replay").strip().toLowerCase(Locale.ROOT);
            if (!Set.of("replay","flashback").contains(fmt)) throw new IOException("format: replay | flashback");
            Path exe=home.resolve(y.getString("converter","ReplayBridge.exe")).normalize();
            Set<String> hide=new HashSet<>();
            if (y.contains("private-commands") && !y.isList("private-commands")) throw new IOException("private-commands must be a list");
            for (Object entry:y.getList("private-commands",List.of())) {
                if (!(entry instanceof String name) || name.isBlank()) throw new IOException("private-commands: invalid command");
                hide.add(name.strip().toLowerCase(Locale.ROOT).replace("/",""));
            }
            Files.createDirectories(home.resolve("tmp"));
            return new Settings(fmt,exe,y.getBoolean("record-commands",true),y.getBoolean("eternal-chest",true),
                Set.copyOf(hide),y.getBoolean("recover-tmp",true),home);
        } catch(Exception ex) { throw new IllegalArgumentException("settings.yml: "+ex.getMessage(),ex); }
    }
    void apply(Settings s) {
        settings=s;
        Path home=s.home;
        log.info("Replay format: "+s.format+", commands="+s.commands+", eternal="+s.chests+" ("+home.resolve("settings.yml")+")");
        if (s.format.equals("flashback") && !regular(s.converter)) log.warning("Missing "+s.converter+"; keep MCPR on failure");
        if (s.recover) {
            Set<Path> skip=new HashSet<>(live);
            for (var cam:Bukkit.getPhotographerManager().getPhotographers()) skip.add(abs(Path.of("replay",cam.getId()+".tmp")));
            long cutoff=System.currentTimeMillis();
            worker.execute(()->{ scan(home.resolve("tmp"),skip,cutoff,true); scan(abs(Path.of("replay")),skip,cutoff,false); });
        }
    }
    private final Set<ExecutorService> writers=ConcurrentHashMap.newKeySet();
    void open(Path dir, ExecutorService writer) { live.add(abs(dir)); writers.add(writer); }
    void finished(Path dir, ExecutorService writer) {
        live.remove(abs(dir));
        writer.shutdown();
        writers.remove(writer);
    }
    void closed(Path dest,long crc,Settings s) {
        if (!s.format.equals("flashback")) return;
        Path src=abs(dest);
        try { worker.execute(()->{
            try {
                if (!regular(src) || !src.toString().endsWith(".mcpr") || Files.size(src)==0) return; // discarded camera
                try (ZipFile z=new ZipFile(src.toFile())) {
                    if (z.getEntry("recording.tmcpr").getCrc()!=crc || (z.getEntry("inventory.jsonl")==null)!=(z.getEntry("inventory-format.json")==null)) throw new IOException("Not this recording");
                }
                Path out=target(src,".zip");
                flash(s,src,out);
                // Never delete unrelated or changed files. Compare all source entries with the new archive first.
                if (sameRecording(src,out,crc)) Files.delete(src);
                else log.warning("Non-identical companion; retaining "+src);
                log.info("Published Flashback: "+out);
            } catch (InterruptedException interrupted) { log.warning("Converter stopped; keeping MCPR: "+src); }
            catch(Exception | LinkageError ex) { log.log(Level.SEVERE,"Keeping MCPR: "+src,ex); }
        }); } catch (RejectedExecutionException ex) { log.warning("Stopping; retaining "+src); }
    }
    private static boolean regular(Path p) { return Files.isRegularFile(p,LinkOption.NOFOLLOW_LINKS); }
    private static Path target(Path p,String ext) throws IOException {
        String base=p.getFileName().toString().replaceFirst("(?i)(?:[.](?:mcpr|zip|tmp))+$","");
        if (base.isBlank()) throw new IOException("Bad file name");
        Path dst=p.resolveSibling(base+ext);
        if (Files.exists(dst,LinkOption.NOFOLLOW_LINKS)) throw new IOException("Refusing overwrite: "+dst);
        return dst;
    }
    private static final Map<String,String> TRACK=Map.of("recording.tmcpr","iseeyou/packets.bin",
        "metaData.json","iseeyou/metaData.json","markers.json","iseeyou/markers.json",
        "inventory.jsonl","inventory.jsonl","inventory-format.json","iseeyou/inventory-format.json");
    private static boolean sameRecording(Path src,Path zip,long crc) throws IOException {
        try (ZipFile a=new ZipFile(src.toFile()); ZipFile b=new ZipFile(zip.toFile())) {
            if (a.getEntry("recording.tmcpr").getCrc()!=crc || b.getEntry("metadata.json")==null || b.getEntry("c0.flashback")==null) return false;
            for (ZipEntry e:Collections.list(a.entries())) {
                if (e.getName().equals("recording.tmcpr.crc32")) continue;
                String name=TRACK.get(e.getName()); if (name==null) return false;
                ZipEntry other=b.getEntry(name); if(other==null || e.getSize()!=other.getSize() || e.getCrc()!=other.getCrc()) return false;
                try (InputStream i=a.getInputStream(e); InputStream j=b.getInputStream(other)) {
                    byte[] buf=new byte[65536], copy=new byte[buf.length];
                    for (int n;(n=i.read(buf))!=-1;) if (j.readNBytes(copy,0,n)!=n || !Arrays.equals(buf,0,n,copy,0,n)) return false;
                    if(j.read()!=-1) return false;
                }
            }
            return true;
        }
    }
    private static void flash(Settings s,Path src,Path dst) throws Exception {
        if (!regular(s.converter)) throw new IOException("Converter unavailable: "+s.converter);
        Process p=new ProcessBuilder(s.converter.toString(),"--convert",src.toString(),dst.toString())
            .redirectInput(ProcessBuilder.Redirect.INHERIT).redirectOutput(ProcessBuilder.Redirect.INHERIT)
            .redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try {
            if (!p.waitFor(30,TimeUnit.MINUTES) || p.exitValue()!=0 || !regular(dst)) throw new IOException("ReplayBridge conversion failed");
        } catch (InterruptedException ex) { Thread.currentThread().interrupt(); throw ex; }
        finally { if(p.isAlive()) p.destroyForcibly(); }
    }
    private void scan(Path root,Set<Path> skip,long cutoff,boolean inbox) {
        if(!Files.isDirectory(root,LinkOption.NOFOLLOW_LINKS)) return;
        try (var paths=Files.walk(root,5)) {
            for (Path p:paths.filter(x->{
                String n=x.getFileName().toString().toLowerCase(Locale.ROOT);
                return n.endsWith(".tmp") || (inbox && (n.endsWith(".mcpr") || n.endsWith(".zip")));
            }).sorted().toList()) {
                if (Thread.currentThread().isInterrupted()) return;
                try {
                    if (skip.contains(p) || live.contains(p) || Files.isSymbolicLink(p) || Files.getLastModifiedTime(p).toMillis()>cutoff) continue;
                    if (p.toString().endsWith(".tmp") && (Files.isDirectory(p) || regular(p)) || inbox && regular(p)) recover(p,cutoff);
                } catch(Exception | LinkageError ex) { log.log(Level.WARNING,"Preserved tmp: "+p+" / "+ex); }
            }
        } catch (Exception ex) { log.log(Level.WARNING,"Replay tmp scan: "+root,ex); }
    }
    private static void extract(InputStream in,Path out,long max) throws IOException {
        try (in; var os=new BufferedOutputStream(Files.newOutputStream(out,StandardOpenOption.CREATE_NEW))) {
            byte[] b=new byte[65536]; for(int n;(n=in.read(b))!=-1;) {
                if ((max-=n)<0) throw new IOException("Entry exceeds size limit"); os.write(b,0,n);
            }
        }
    }
    private static long limit(String name) { return switch(name) {
        case "recording.tmcpr" -> 768L<<20; case "inventory.jsonl" -> 128L<<20; case "markers.json" -> 16L<<20; default -> 1L<<20;
    }; }
    private static void stage(Path p,Path work,long cutoff) throws IOException {
        if (Files.isDirectory(p,LinkOption.NOFOLLOW_LINKS)) {
            boolean fb=regular(p.resolve("iseeyou/packets.bin"));
            if (Files.isSymbolicLink(p.resolve("iseeyou"))) throw new IOException("linked data directory");
            for (String name:TRACK.keySet()) {
                Path src=p.resolve(fb?TRACK.get(name):name);
                if (!regular(src)) continue;
                if (Files.getLastModifiedTime(src).toMillis()>cutoff) throw new IOException("active");
                extract(Files.newInputStream(src),work.resolve(name),limit(name));
            }
        } else try (ZipFile z=new ZipFile(p.toFile())) {
            boolean fb=z.getEntry("iseeyou/packets.bin")!=null;
            if (z.size()>32768) throw new IOException("too many entries");
            for (String name:TRACK.keySet()) {
                String key=fb?TRACK.get(name):name; ZipEntry e=z.getEntry(key); if(e==null) continue;
                if(z.stream().filter(x->key.equals(x.getName())).count()!=1) throw new IOException("duplicate "+key);
                Path out=work.resolve(name); extract(z.getInputStream(e),out,limit(name));
                if(crc(out)!=e.getCrc()) throw new IOException("ZIP CRC error: "+key);
            }
        }
    }
    private static long crc(Path path) throws IOException {
        CRC32 crc=new CRC32(); try(var in=new CheckedInputStream(Files.newInputStream(path),crc)) { in.transferTo(OutputStream.nullOutputStream()); }
        return crc.getValue();
    }
    private void recover(Path src,long cutoff) throws Exception {
        Settings s=settings; boolean toFlash=s.format.equals("flashback");
        if (src.toString().endsWith(toFlash?".zip":".mcpr")) return;
        Path dest=target(src,toFlash?".zip":".mcpr");
        Path work=Files.createTempDirectory(src.getParent(),".icu-stage-");
        try {
            stage(src,work,cutoff);
            Path raw=work.resolve("recording.tmcpr"),meta=work.resolve("metaData.json"),seal=work.resolve("inventory-format.json");
            if (!regular(raw) || !regular(meta)) throw new IOException("No reversible packet track");
            JsonObject m=JsonParser.parseString(Files.readString(meta)).getAsJsonObject();
            if (!"MCPR".equals(m.get("fileFormat").getAsString()) || m.get("fileFormatVersion").getAsInt()!=14) throw new IOException("MCPR v14 required");
            long last=0,bytes=Files.size(raw); boolean play=false;
            try (DataInputStream in=new DataInputStream(new BufferedInputStream(Files.newInputStream(raw)))) {
                while(bytes>0) {
                    int ms=in.readInt(),n=in.readInt(); if(n<=0 || n>16777216 || (bytes-=n+8)<0 || ms<0 || ms>86400000) throw new IOException("truncated/invalid frame");
                    int id=in.readUnsignedByte(); if (id==3) play=true; in.skipNBytes(n-1); last=Math.max(last,ms);
                }
            }
            if(!play || last==0) throw new IOException("Incomplete stream");
            if(!m.has("duration") || m.get("duration").getAsLong()<last) { m.addProperty("duration",last); Files.writeString(meta,m.toString()); }
            if (!regular(seal)) {
                if (m.get("protocol").getAsInt()!=protocol) throw new IOException("Recover unsealed recordings on their original server version");
                // The template interface was renamed after 1.21.1; use the runtime field type.
                var field=GameProtocols.class.getField("CLIENTBOUND_TEMPLATE");
                var bind=field.getType().getMethod("bind",java.util.function.Function.class);
                var registry=RegistryFriendlyByteBuf.decorator(MinecraftServer.getServer().registryAccess());
                var codec=((net.minecraft.network.ProtocolInfo<?>)bind.invoke(field.get(null),registry)).codec();
                new PacketFilter(protocol,codec).finish(work,new CRC32());
            } else {
                var f=JsonParser.parseString(Files.readString(seal)).getAsJsonObject();
                int layers=f.get("layers").getAsInt();
                if(f.get("schema").getAsInt()!=1 || (layers!=3 && layers!=InventoryTrack.MAX_ITEM_DEPTH) || f.get("crc").getAsLong()!=crc(raw) || !regular(work.resolve("inventory.jsonl"))) throw new IOException("Invalid inventory seal");
            }
            Path mcpr=work.resolve("stage.mcpr");
            try (ZipOutputStream out=new ZipOutputStream(new BufferedOutputStream(Files.newOutputStream(mcpr)))) {
                for (String name:TRACK.keySet()) if(regular(work.resolve(name))) {
                    out.putNextEntry(new ZipEntry(name)); Files.copy(work.resolve(name),out); out.closeEntry();
                }
                out.putNextEntry(new ZipEntry("recording.tmcpr.crc32")); out.write(Long.toString(crc(raw)).getBytes(java.nio.charset.StandardCharsets.US_ASCII)); out.closeEntry();
            }
            if (live.contains(src) || settings!=s || Files.getLastModifiedTime(src).toMillis()>cutoff) throw new IOException("Source or configuration changed");
            if (toFlash) flash(s,mcpr,dest); else Files.move(mcpr,dest);
            log.info("Recovered "+dest+" (original tmp retained)");
        } finally {
            try (var paths=Files.list(work)) { for (var f:paths.toList()) Files.deleteIfExists(f); }
            Files.deleteIfExists(work);
        }
    }
    // Only scan the configured template, not arbitrary sibling directories or unrelated ZIPs.
    void expire(RecordingConfig c) {
        worker.execute(()->{
            long cutoff=System.currentTimeMillis()-TimeUnit.DAYS.toMillis(c.days());
            for (String template:new LinkedHashSet<>(List.of(c.path(),c.instantPath(),c.suspiciousPath()))) {
                Path path=abs(Path.of(template)), parent=path.getParent();
                if (parent==null || parent.getParent()==null || !Files.isDirectory(parent,LinkOption.NOFOLLOW_LINKS)) continue;
                String pattern=java.util.regex.Pattern.quote(path.getFileName().toString())
                    .replace("${name}","\\E.+\\Q").replace("${uuid}","\\E[0-9a-fA-F-]{36}\\Q");
                try (var folders=Files.list(parent)) {
                    for (Path dir:(Iterable<Path>)folders::iterator) {
                        if (plugin.config!=c || Thread.currentThread().isInterrupted()) return;
                        if (!dir.getFileName().toString().matches(pattern) || !Files.isDirectory(dir,LinkOption.NOFOLLOW_LINKS)) continue;
                        try (var files=Files.list(dir)) {
                            for (Path p:(Iterable<Path>)files::iterator) {
                                if (plugin.config!=c || Thread.currentThread().isInterrupted()) return;
                                if (!regular(p) || !p.getFileName().toString().matches("[0-9]{4}-[0-9]{2}-[0-9]{2}[@_][0-9]{2}-[0-9]{2}-[0-9]{2}[-_a-zA-Z0-9]*[.](mcpr|zip)")) continue;
                                if (Files.getLastModifiedTime(p).toMillis()>=cutoff) continue;
                                try (ZipFile z=new ZipFile(p.toFile())) {
                                    if (z.getEntry("recording.tmcpr")==null && z.getEntry("iseeyou/packets.bin")==null) continue;
                                } catch (ZipException invalid) { continue; }
                                if (plugin.config==c) Files.delete(p);
                            }
                        }
                    }
                } catch(IOException ex) { log.warning("Replay retention: "+ex); }
            }
        });
    }
    // Include cameras already removed by a quit or filter change: their final ZIP may still be in flight.
    void shutdown() {
        long until=System.nanoTime()+TimeUnit.SECONDS.toNanos(6);
        try {
            for (var w:List.copyOf(writers)) {
                if (!w.awaitTermination(Math.max(0,until-System.nanoTime()),TimeUnit.NANOSECONDS)) {
                    log.warning("Recorder still finishing; retaining its source if conversion is unavailable");
                }
            }
            worker.shutdown();
            if (!worker.awaitTermination(2,TimeUnit.SECONDS)) {
                worker.shutdownNow();
                if(!worker.awaitTermination(1,TimeUnit.SECONDS)) log.warning("Format worker is still finishing");
            }
        } catch(InterruptedException ex) { worker.shutdownNow(); Thread.currentThread().interrupt(); }
    }
}
