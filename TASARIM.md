# L4D2 VR güncelleme tasarımı

Temel: sd805/l4d2vr. El kodu: keyou91/l4d2vr (`L4D2VR/vr_hands`) örnek alınarak.
Silah bırakma, alma ve kılıf sadece lobiyi biz kurduğumuzda (listen server) çalışır.

## Eller
- İki el bağımsız, kontrolcüleri takip eder (SteamVR eldivenleri).
- Oyunun kendi kolları görünmez.
- Eldiven yerine oynanan karakterin kolu görünür (`VR/hands/arms_<karakter>_left|right.vrhand`). Dosyaları `tools/bake_arms.py "<oyun klasörü>"` oyunun kendi modellerinden üretir; oyunun dosyalarından geldikleri için dağıtılmaz. Dosya yoksa eldiven görünür.
- Sadece el takip edilir. Omuz gövdeden (`VrBody`), dirsek hesapla bulunur (`HandArm`), ön kol bilekten dirseğe doğru burulur.
- config.txt: `VRArms=false` eldivenlere döner.

## Sağ el: kavrama
- Eşya sadece sağ grip basılıyken elde durur.
- El eşyaya yakın değilse grip bir şey almaz.
- Grip bırakılınca: el kılıf bölgesindeyse eşya kılıfa girer, değilse yere düşer.
- Çubukla eşya değiştirme YOK. Eşya sadece kılıftan veya yerden elle alınır.
- Anlık gevşeme toleransı: ~0,2 sn.
- El boşken sadece eldiven görünür, ateş edilemez (arka planda gizli tabanca).
- Use tuşu (B) kapı, buton, cephane ve arkadaş kaldırmada çalışır, silah almaz.

## Kılıflar
| Bölge | Eşya |
|---|---|
| Sağ omuz | Ana silah |
| Sol omuz | Sağlık kiti (defibrilatör ve cephane paketi de bu yuvada) |
| Sağ bel | Tabanca veya yakın dövüş silahı |
| Sol bel | Bomba (molotof, boru bombası, kusmuk) |
| Göğsün ortası | Hap / adrenalin |

- Kılıftaki eşyanın modeli vücutta görünür.
- El bölgeye girince titreşim ve hafif parlama.
- Bir bölge sadece kendi türünü kabul eder; yanlış bölgede bırakılan eşya yere düşer.
- Kılıflar kafayı değil gövdeyi takip eder.
- Yerleri ve boyutları şimdilik `vr_body.cpp` içinde, sonra config.txt'ten ayarlanacak.

## Takım arkadaşından alma
- Yerden alma ile aynı hareket: boş el arkadaşın elindeki, sırtındaki, belindeki eşyanın yanında kavrar (`TeammateItems`, `TeammateRadius`). Yerler modelin bağlantı noktalarından gelir. Eşya ondan silinir.
- Çift tabancanın biri onda kalır. Yerde yatanın tabancası alınmaz. Oyun eşyayı vermezse (aynısı zaten bende) sahibine döner. Silahın yedek mermisi de gelir.

## İkinci silahın dolumu
- Şarjör boşalınca betik doldurur ve `ent_debugkeys` ile haber verir (-numara - 40000). Mod o eldeki silahı eğer, şarjörü çıkarıp takar (`TiltForReload`, `MoveMagazine`). Etkin silahın dolumunu oyun yapar.

## Çift tabanca
- Her tetik çekişi sıraya girer; oyun o atışı bitirene kadar (istemci ve sunucu) etkin el değişmez (`UpdatePairShots`).
- Oyun sıkan tabancayı mermi sayısının tekliğine göre seçer. İki tabanca aynı göründüğü için hareket edeni sıkan ele verilir (`GetPairPart`), oyunun alev ve kovanı gizlenip doğru namluda gösterilir (`dCreateParticle`).

## Kapılar
- Kapı `PlayerOpen` / `PlayerClose` girdileriyle oynatılır (botlar da böyle yapar), `Use` işe yaramaz.
- El kapıya doğru itince açılır, açık kapı kapanma yönünde itilince kapanır (`TouchDoors`, betikte `Touch`). Yakın dövüş silahı tutan el kapıyı itmez, kırar.
- Boş elle kavramak da açıp kapatır. Güvenli oda kapısı sadece kavranınca çalışır.

## Kumanda takibi
- Quest kumandadan el takibine geçince ALVR tuş ve çubuk bırakmalarını kaybediyor (kendi kendine dönme, takılı tetik). Mod bu sırada eldekini tutar, tetiği ve çubuğu yok sayar, dönünce takılı kalanı değişene kadar saymaz (`VR::UpdateControllers`, `FilterStick`). Asıl çözüm Quest'te el takibini kapatmak.
- Yakın dövüş silahında tetik çalışmaz, savrulur.

## Dosyalar
- `L4D2VR/vr_body`: kılıf bölgeleri. `L4D2VR/vr_grab`: kavrama ve bırakma mantığı.
- `L4D2VR/vr_fit`: eşyayı eldivene oturtma (oyunun gizli elinin tuttuğu noktadan hesaplar).
- `L4D2VR/scripts/l4d2vr.nut`: yere bırakma ve yerden alma. Oyunda `left4dead2/scripts/vscripts` içinde de durmalı.
- config.txt'te `PhysicalGrab=false` hepsini kapatır.

## Sol el
- Kılıflardan ve yerden sağ el gibi eşya alır. Eşya hangi eldeyse o elin tetiği kullanır, öbürü iter.
- Eşya elden ele geçer: öbür elin gripi basılıyken ilk el bırakır.
- İki elde farklı eşya olabilir. Oyun tek etkin silah bildiği için tetiği çekilen elin eşyası etkin yapılır, öbürünü mod çizer (`vr_fit`, son görülen duruşundan).
- Aynı yuvadan iki eşya (tabanca + balta, iki ana silah): oyun yuvada tek eşya tutar. İkincisini betik görünmez halde saklar (`Stash`), tetik çekilince veya savrulunca envanterdekiyle takas eder. Kılıfa konunca da saklı kalır. Harita değişince saklanan kaybolur. Tabancalar saklanırken silinir, geri alınırken yeniden verilir (oyun çift tabancayı yere bırakınca ikiye bölüyor). Betik ve konsol kaydı: `left4dead2/ems/l4d2vr.txt`.
- İki elle aynı anda ateş: oyun tek silahı ateşler, öbürünü mod ateşler. `l4d2vr.nut` içindeki `Shoot` şarjörü ve sesi yönetir, atışı `ent_debugkeys` ile onaylar (eksi: şarjör boş). Onay gelince `Hooks::FireBullets` oyunun kendi mermi işlevini çağırır: hasar sunucuda (`dPlayerItemPostFrameServer`), duvar izi, kan, mermi izi, namlu alevi ve boş kovan istemcide (`ShowQueuedEffects`). Ses oyuncunun kendisinden, ayrı kanaldan çalınır (`Hooks::PlayGunSound`), mermi izi o silahın namlusundan başlatılır (`dCreateTracer`). Bir el yakın dövüş silahını savururken öbür eldeki silah da böyle ateşlenir. Onay hiç gelmezse hasarı betik verir (`Guns` tablosu). Tek elle sıkınca gerçek silah geçişi yapılır.
- Etkin olmayan silah, oyundaki ellerin durduğu bir andaki pozuyla çizilir (`restBones`).
- Çift tabanca: iki tabanca bir eldeyse boş elle grip basmak ikincisini verir (yakında alınacak başka eşya yoksa). Eklenti modellerinde ikinci tabancanın kemikleri el kemiğinin altında olabilir, ikisi de destekleniyor. Hangi elin tetiği çekilirse o el nişan alır.
- İki elle tutma: ana silah, yakın dövüş ve testerede boş el silahı kavrar, yönü iki el belirler. Silah tutan bütün eldivenler (ana el ve destek eli) silaha kenetlenir (`VR::UpdateGloves`).
- Uzun saplı yakın dövüş silahları sapın altından tutulur (kaydırma tablosu `vr_fit.cpp`).
- Grip ile silahın ön kısmını kavrar, silahın yönünü iki el belirler. Bırakınca serbest kalır.

## Dürbün
- Dürbün göze iyice yaklaşınca camın içinde yakınlaştırılmış görüntü, uzaklaşınca kapanır.
- Sabit 4x. Ayrı 2B zoom ekranı kullanılmaz.
- Silahlar: av tüfeği, askeri keskin nişancı, SG552, AWP, Scout.

- Kod: `L4D2VR/vr_scope` (mercek yerleri silah modellerinden ölçüldü). Görüntü 768x768.
- Göz merceğe 27 cm kala belirir, 20 cm'de tam açılır.
- config.txt: `ScopeZoom=4` yakınlaştırma.

## Elle dolum
- Otomatik dolum yok: oyunun `Reload` işlevleri (sunucu ve istemci, `dReload...`) oyuncunun silahında engellenir. Karar silahın kendi numarasıyla verilir (`VrReload::IsBlocking(weaponID)`), çünkü oyun silah çekilirken (`Deploy`) de doldurur. Parçaları 1 sn boyunca bulunamayan silah `m_Unknown` listesine girer ve oyuna bırakılır. Kod: `L4D2VR/vr_reload`, mermi sayımı `l4d2vr.nut` (`EjectMagazine`, `InsertMagazine`, `RackSlide`, `InsertShell`).
- X şarjörü düşürür (iki silah varsa önce boş olanı). Boş el **tetikle** belden yeni şarjör alır, tetik basılı kaldıkça elde durur, yuvaya yaklaşınca oturur (tabancada kabzanın 17 cm altına kadar, eller çarpışmasın diye). Yuvadan uzakta tetik bırakılırsa düşer. Takılı şarjör de tetikle çekilip çıkarılır.
- Mermi bitince tabancanın sürgüsü arkada kalır. Yeni şarjörden sonra sürgü elle (tetikle tutup geri çekerek) ya da B ile kapanır (`ReleaseSlide`), mermi namluya girer. Şarjör takmadan B sürgüyü boşa kapatır (`isClosed`); sonra takılan şarjörde sürgüyü elle çekmek gerekir. Namluda mermi kaldıysa gerekmez.
- Dolu silahta sürgü boş yere çekilirse namludaki mermi düşer, her çekişte bir eksilir (`RackSlide` bit 4).
- Yere düşen şarjördeki mermiler kaybolur. Elle çıkarılan şarjör geri takılabilir ya da kemere bırakılınca mermileri yedeğe döner (`OldMagazine`). config.txt: `LoseMagazineAmmo=false` hep yedeğe döndürür.
- Pompalılar (pump, chrome) her atıştan sonra kurulur: ön kabzayı tutan el geri 5,5 cm, sonra ileri (`UpdatePump`). Kurulmadan ateş etmez. Oyunun atış animasyonundaki pompa sesi ve kovan olayları bellekteki modelden kapatılır (`RemovePumpEvents`), silah hep durgun pozuyla çizilir. config.txt: `PumpAction=false`.
- Pompalılara fişek tek tek takılır.
- İki elde silah varken dolum için biri kılıfa konmalı. Çift tabancada tek şarjör ikisini doldurur.
- Parçaların yeri `Parts` tablosunda. Tabloda olmayan modeli elde oyun kendisi doldurur. config.txt: `ManualReload=false` kapatır.

## Geri tepme ve ağırlık
- `L4D2VR/vr_feel`: silahı kabza etrafında çevirir, model ve mermi yönü aynı dönüşü kullanır. İki el gereken silah tek elle 1,9 kat teper, 2,2 kat geç döner. Tepme sunucu atışından sonra başlar, yoksa sunucunun mermisi kaymış açıdan çıkar.
- config.txt: `Recoil=1.0`, `WeaponWeight=1.0` (0 kapatır). `GunAngle=10`: silahların ham pozdaki 45 dereceye ek olarak kaç derece aşağı baktığı.

## Vücuda dokunarak kullanma
- `L4D2VR/vr_touch`: hap ağza götürülünce içilir, adrenalin bacağa saplanınca (0,8 m/sn) kullanılır; tetik bunlarda çalışmaz. Boş elle göğüste tetik: fener. config.txt: `PhysicalItems`, `ChestLight`.
- Sağlık kiti: kit bir eldeyken öbür el kitin yanında tetikle sargıyı alır, kiti tutan kolun etrafında 3 tur döner. İyileştirmeyi oyun yapar: `QuickHeal` süreyi (`first_aid_kit_use_duration`) kısa süre 0.1 yapar, mod ateş tuşuna basar.
- Molotof ve boru bombası: öbür boş elin tetiği çakmak çıkarır, alev fitile 0,25 sn değince yanar. Öbür eldeki yanan sigara ya da puro da yakar (`VrSmoke::GetEmber`, uç fitile 6 cm'den yakın, 0,45 sn). Yanıkken ateş tuşu basılı tutulur (oyunda pim çekili), grip bırakılınca oyun atar, `ThrowPrimed` atılanı elin yerine ve hızına getirir. Yakılmadan bırakılan yere düşer. Kusmukta tetik basılıyken grip bırakılır.
- Oyunun kendi molotof alevi yakılana kadar engellenir (`dDispatchParticleAttached`).

## Merdiven
- `L4D2VR/vr_climb`: boş el merdiveni gripple tutar, el sabit kalır, oyuncu hareket eder. Oyunun `CGameMovement::LadderMove` işlevi (istemci ve sunucu) çalışır, sadece hızı değiştirilir. Oyunun merdivende silahı kaldırması (`dMountLadder`, `dLeaveLadder`, `dShowsWeapon`, `dShowsWeaponServer`; gizlenen silahı `KeepWeaponVisible` ve `MoveOnLadder` geri açar) kapalıdır: bir el tutarken öbürü silah çekip ateş edebilir. Çubukla tırmanılmaz; el yokken merdivende asılı kalınır, zıplayınca atlanır. Tepede son çekiş (tutulan yer tepeye 36 birimden yakın) otomatik üste çıkarır, tepenin 50 birimi içinde çubuk da çalışır. config.txt: `HandClimbing=false`.

## Duvarlar
- `L4D2VR/vr_solid`: kafadan ele, elden namluya kutu izleri; el duvarda durur (`VrFeel::SetPush`), namlu ise yüzeye dayanıp yana döner (`LeanAgainst`, `VrFeel::SetDeflection`): eğik duvarda kaydığı yöne, dik duvarda içeri (sağ elde sola, sol elde sağa), en çok 72 derece. Fazlası eli geri iter. Mermi de o yöne gider. İnsanlar, zombiler ve küçük eşyalar engel sayılmaz. config.txt: `SolidHands=false`.

## Saat ve ekran yazıları
- Sol bilekte yuvarlak saat (`BuildWatch`, `VrSights::DrawWatch`): dış halka can (yeşil / 40 altı sarı / 25 altı kırmızı, geçici can koyu), ortada artı işaretiyle can, altında şarjör işaretiyle eldeki silahın yedek mermisi, en altta üç arkadaşın canı (botların istemci sınıfı `SurvivorBot`) baş harfleriyle (yatan kırmızı, ölen sönük). Can 25 altındayken bilek nabız gibi titrer (`WatchPulse=false` kapatır). Elde tutulan şarjörün yanında içindeki mermi yazar.
- Ekran yazıları sadece istenince (sağ çubuk yukarı) gelir. Görünmüyorken çizilmez, görünürken tek göz için çizilir (`m_SkipHudPaint`). config.txt: `WristWatch=false`.

## Vücut
- Aşağı bakınca oyuncunun kendi modeli görünür (`L4D2VR/vr_player`). Oyunun animasyonu kullanılır; kafa ve kollar gizlenir, gövde başlığın altına kaydırılır, boy başlığın yüksekliğine uyar. config.txt: `VRBody=false` kapatır.
- Taşınan eşyalar vücutta çizilir (`VrPlayer::CollectItems`): ana silah ve sağlık kiti sırtta, tabanca / yakın dövüş sağ belde, bomba sol belde, hap göğüste. Yerleri `vr_player.cpp` başındaki `Place` satırlarında. Bir eşyanın modeli ilk kez ele alınınca öğrenilir, o zamana kadar vücutta görünmez.

## Bırakma ve fırlatma
- Bırakılan eşyanın oyundan gelen ileri hızı silinir, sadece elin hızı kalır (bırakmadan önceki 0,1 sn'nin en hızlı anı). 0,7 m/sn altı düz düşer.

## Nişangahlar
- Dört model, kodla çizilir (`vr_sight_mesh`): açık nişangah, tüp kırmızı nokta, holografik, 3x dürbün. Kendi yapımımız, hazır model dosyası yok.
- Silahtaki yerleri `Mounts` tablosunda (silah modellerinden ölçüldü). Eklenti modelleri sağlama toplamıyla ayrılır; tabloda olmayan modele nişangah takılmaz. Kendi dürbünü olan silahlara da takılmaz.
- Nokta merminin gittiği yönü gösterir, göz kaysa da hedefte kalır. Mermi avuçtan değil nişan hattından çıkar (`VrSights::GetShotOrigin`); nişangah yoksa silahın kendi gez-arpacık hattından.
- Nişangahlar haritadaki silahların (`CWeaponSpawn`) yanında durur (`FindPlaces`, `FindPlace`): 260 birim içinde her çeşitten bir tane, başlangıç bölgesinde silah başına iki, başka yerde bir. Boş elle grip alır, öbür eldeki silahın üstünde bırakınca takılır, eskisi yere düşer (`Drop`). Havada bırakılan da düşer. Silahtaki ancak başka nişangah 2,5 m içindeyken ya da başlangıç bölgesinde sökülür. Eldeyken tetik nokta rengini değiştirir. Uzaktan görünsün diye camı hafif parlar (`AddLight`).
- Metal: `VR/sight_metal.vrtex`, oyunun `ak47.vtf` kaplamasındaki toz kapağından üretildi (kullanıcının oyun dosyasından, dağıtılmaz). `MetalShaderSource` üç eksenden giydirir, çiziklerde boya altından çelik çıkar. Renkler `Bodies`: kırmızı, mavi, çöl, zeytin.
- Seçim silah türüne göre `VR/sights.txt` içinde saklanır. Dosya yoksa her silahın hazır bir nişangahı vardır.
- Kod: `L4D2VR/vr_sights`.

## Vurma (yumruk, dipçik)
- Eli savurmak artık oyunun geniş itmesini (`+attack2`) çalıştırmaz. Sadece elin ya da tutulan silahın (dipçikten namluya) gerçekten değdiği zombi vurulur: `VrAction::Strike`, sonuç `l4d2vr.nut` içinde `Hit`. Eski itme: `GameShove=true`. Sunucu bizde değilse (`m_IsHost` değil) hep eski itme çalışır.
- Normal zombi: yumruk ilk vuruşta düşürür, sonra %40; uzun silah %70 / %95, tabanca %30 / %60 öldürür. Özel zombiler hasar alır (8 / 18 / 35) ve sendeler (charger ve tank hariç).
- Arkadaşa kit/hap verme: eşya eldeyken B, ya da yanında yavaşça bırakmak. Yakın dövüş silahı ve bomba tutan el hariç.
- config.txt: `ShoveSpeed=2.2` gereken hız (m/sn), 0 kapatır.

## Başkalarına dokunma (`L4D2VR/vr_action`)
- İstemcideki varlıklar 0,1 sn'de bir sınıf adına göre bulunur (`UpdateTargets`), yerleri her karede okunur.
- Yerdeki arkadaş: boş elle grip, 3 sn tut, sonra yukarı çek (`PullUp`, `ReviveFromIncap`). `HelpByHand=false` kapatır.
- Arkadaşı sarma: sargı eldeyken onun gövdesi/kolu çevresinde 3 tur (`VrTouch::WrapTeammate`, `HealMate`): eksik canın %80'i.
- Elden verme: bomba, kit, hap; arkadaşın o yuvası boşsa (`GiveTo`).
- Zombi tutma: boş elle grip. Ayaktakinin boynu, yerde yatanın en yakın yeri. Oyun normal zombileri `DrawModelExecute` dışında çizer; bu yüzden `C_Infected` tablosundaki `GetRenderOrigin` / `GetRenderAngles` değiştirildi (`Hooks::WatchZombies`): tutulan zombi için elin yerini söyler (`VrAction::PoseZombie`). Kemikler `m_CachedBoneData` içinden okunur. Sunucuda `Choke` saniyede 30 kez aynı kemiği ele taşır. Hasarı `Hooks::dTakeDamage` keser (bırakınca 0,5 sn daha). En çok 20 sn. `ZombieGrab=false`.
- Ceset sürükleme: normal zombinin cesedi `C_InfectedRagdoll`, fiziği `CRagdoll2` (PhysX). Tutulan parçanın hızı her karede ele doğru verilir. Tutulan yer iskeletin iki eklemi arasıdır (`Limbs`: kol, bacak, boyun, gövde); çizilen el oraya kenetlenir ve parmaklar uzva göre döner (`GetGlove`, `UpdateGloves` içinden, ceset çizildikten sonra). Özel zombilerinki eski `CRagdoll`. Yerdeki eşyalar önceliklidir (0,22 sn).
- Silkelenme: elin hızlı yön değiştirmeleri sayılır, 14 tanesi saldıranı sendeletir; charger sendelemez, 120 hasar alır. `Struggle=false`.
- Kulak çınlaması: kaybolan boru bombası (10 m) ve bomba atar mermisi (7 m) patlama sayılır, `dsp_player` 35-37 (çınlama) ve 32-34 (boğuk). Tüp ve bidon patlamaları anlaşılamıyor. `EarRinging=false`.

## Silah hissi (ek)
- Dipçik omuzda (`VrFeel::IsShouldered`): tepme x0,55, ağırlık x0,7; tek elle x1,15 / x1,2.
- Oyunun geri tepme ve çekme animasyonu silahı elin içinde kaydırıyordu. `VrFit::HoldStill` çizilen kemikleri silahın dinlenme yerine geri taşır, sadece sürgü ve şarjör gibi parçalar oynar; eldiven de aynı yere bağlıdır (`UpdateGloves`). Tepmeyi yalnız `VrFeel` verir. Oyunun kendi doldurduğu silahlarda kapalı.
- Isı silah başına tutulur, 22 sn'de üçte birine iner. `GetBarrelInfo`: atış başına ısı ve namlu biçimi (`VrSights::Barrel`, silah modellerinden ölçüldü). Parlama `DrawGlows` silahın o an çizilen kemiklerine bağlı; 0,3 üstü duman, 0,8 üstü alev. `BarrelHeat=1.0` çarpan, 0 kapatır.
- Fener silahın ucundan ve namlunun yönünde (`CFlashlightEffect::UpdateLight` kancası). `GunLight=false`.
- Can 32 altında eller titrer, soluk duyulur. `LowHealthEffects=false`.
- Gerçek çömelme: baş alışılmış yüksekliğin 32 cm altına inince (`VR::UpdateCrouch`). Oyunun kamerayı alçaltması geri alınır. Sağ çubuk aşağı basılı tutunca yeniden ölçülür. `RealCrouch=false`.

## Sigara ve puro (`L4D2VR/vr_smoke`)
- Tamamı mod tarafından çizilir. Tetikle tutulur. Yerler: sağ kulak arkası (sadece yanmamış sigara), dudak, el, yer.
- Yakma: öbür boş elin tetiği çakmak çıkarır (45 cm'den yakınken) ya da kızaran namluya 0,45 sn değdirmek (`LightAtBarrel`, ısı 0,25 üstü, eldeki ve ağızdaki için).
- Sigara `BurnTime` 85 sn, puro 330 sn; çekerken 2,4 kat hızlı. Kül uzar ve düşer.
- Duman: ipliği `AddRibbon` (`UpdateTrails`), üflenen bulut `AddPuff`. Çakmak ve namlu alevi `FlameShaderSource`.
- Paketler (`UpdatePacks`, her birinde 7 sigara ya da puro) haritadaki silahların yaklaşık üçte birinin yanında, üçte biri puro kutusu. Dünyadaki parçalar (`AddWorldProp`) sahnenin derinliğiyle çizilir, duvar arkasında görünmez. `Cigarettes=false`.

## Hayatta kalma ayrıntıları (`L4D2VR/vr_life`)
- Tutukluk: namlu çok sıcakken atışta küçük ihtimal (`OnShot`), `VrReload::Jam`. Sürgü çekilince açılır. `GunJams=false`.
- Fişek yatağına bakma: sürgü az çekiliyken `VrReload::GetPeek` fişeğin yerini ve çeşidini verir (`UpdatePeek`). Yer, silah başına `Parts` tablosundaki `Chamber` satırında: namlu ucundan ölçülen boş kovan açıklığı (modellerden çıkarıldı). Tabancalarda fişeğin dibi sürgüyle geri gelir, tutuklukta dik sıkışır; diğerlerinde açıklığın ortasında durur, tutuklukta dışarı eğilir. SG552, AWP ve Scout soldan atar. Pompalılarda pompa çekiliyken görünür. MP5 modelinde açıklık yok, yandaki yuvaya konur.
- Askı: uzun silah fırlatılmadan bırakılırsa göğüste asılı kalır (`VrGrab::CanHang`, `VrPlayer::SlingPlace`). `GunSling=false`.
- Testere ipi: sol el çekene kadar ateş etmez (`UpdateCord`). `ChainsawCord=false`.
- Cephane yığını: yığının yanında kesedeki şarjör yığından eksilir gibi alınır (`IsAtPile`, `TakeFromPile`).
- Zombiyi siper etme: boğazından tutulan zombi önden gelen vuruşu alır (`IsShielded`, `Hooks::dTakeDamage`, `Shield`). `ZombieShield=false`.
- Kan: vuruş ve yakın atış eli kirletir, zamanla kurur (`GetBlood`, eldiven gölgelendiricisi). Silahı oyun çizdiği için silah kirlenmez. `BloodyHands=false`.
- Saplanan kesici: vuruştan sonra elin geri çekmesi gerekir (`UpdateBlade`). `StuckBlades=false`.
- Eşya fırlatma: `prop_physics` sunucuda ele çekilir (`TakeThing`, `MoveThing`, `ThrowThing`, `CheckThings`). `ThrowThings=false`.
- Kenara tırmanma: `VrClimb::GrabLedge` parmakların altında yüzey ve duvar arar. Hareket merdivendeki gibi `LadderMove` kancasından verilir (`GetLedgeVelocity`). `ClimbLedges=false`.
- Topallama ve kan damlası: can azken `GetStride` yürüme girdisini kısar. `Limping=false`.
- Nefes buharı: yağmurlu haritalarda (`CPrecipitation`). `ColdBreath=false` kapatır, `always` her haritada açar.
- El işareti: havada yumruk = dur, işaret parmağı = bak, el sallama = gel (`UpdateSigns`, `Order`). `HandSigns=false`.
- Benzin: bidon ters çevrilince birikinti bırakır (`UpdateFuel`). Çakmak, sigara ya da alev yaklaşınca `Burn` ateş çıkarır. `PourFuel=false`.
- Küçük odada atış: duvarlara ışın atılır (`UpdateRoom`), art arda atışta kulak çınlar. `LoudRooms=false`.

- Yüze kan: yakın vuruş ve atışta `SplashFace`, çizim `VrSights::DrawSplats` (göz önünde 26 cm, her şeyin üstünde). El yüzün önünde hareket edince silinir. `FaceBlood=false`.
- Yanan giysi: ateş hasarı (`dTakeDamage`, tür biti 3) birikince üstü tutuşur, 0,9 sn'de 1 can (8 canın altında durur). Göğse ya da öbür kola vurunca söner. `BurningClothes=false`.
- Smoker dili: `CutTongue` (bıçak dil çizgisine değince), `PullTongue` (boş elle 3 çekiş). Smoker sendeler, hâlâ tutuyorsa ölür. `CutTongue=false`.
- Barikat: 78-170 birimlik eşyalar yerde sürüklenir (`IsBig`). Kapalı kapının önünde bırakılan eşya sabitlenir, kapı gördüğü hasarın %65'ini (küçük eşyada %35) geri alır (`CheckBarricades`).
- Eldeki şarjörün üstünde mermi görünür (`VrReload::GetHeldBullets`, yer: `GunParts::Top`). Mermi modelleri: 9 mm, .50, 5,56, AK (çelik kovan), keskin nişancı, av tüfeği fişeği.
- Ateş kilidi: tetik basılıyken silah atmazsa `VrGrab::UnlockGun` tetiği kısa bırakır, `Unlock` sunucudaki "önce bırak" kilidini açar ve günlüğe yazar. Silahlar bellek adresiyle değil varlık tanıtıcısıyla tutulur (`WeaponIdentity`): `HandState::weapon` ve `GunInHand::weapon` işaretçi gibi görünür ama okunamaz.
- Silahın gerçek kemiği `VrFit::Model::gunBones`: özel modellerde (Glock) silah `weapon_bone` yerine elin altındaki kendi kemiğine bağlı.
- Hız: HUD zaten tek kez çiziliyor. El feneri gölgelerini iki göz için tek kez hesaplamak `SharedShadows=true` ile açılır (`dShadowDepth`, denenmedi, varsayılan kapalı). Günlükte 20 sn'de bir `[Speed]` satırı.

- Çökme izi: `VR::Step` o anki adımı `VR/son_adim.txt` içine yazar, harita açılınca 8 sn boyunca belleği denetler (`[Check]` satırları, `MemoryCheck=false`).

## Tuşlar
- Sağ grip: kavrama (eski: çömelme)
- Sol grip: ikinci el kavrama (eski: şarjör)
- Sol çubuğa basma: çömelme (bir basış çömelir, ikinci basış kalkar)
- X: şarjör
- Sağ çubuk yukarı: skor tablosu (eski: önceki eşya)
- Sağ çubuk aşağı, basılı tutunca: yükseklik sıfırlama (eski: sonraki eşya)

### Takılan tetik, kendi kendine dönme, arkadaştan alma (n27)
- Tetik: silah çekilirken basılı tetik 0,18 sn sonra ateşler (basış son 1,2 sn içinde görüldüyse). Daha eski basış yok sayılır. "Click" kaçarsa analog çekiş (0,7) basış sayılır. İzleme kaybında donan tetik, değeri oynayınca açılır.
- Yeni çekilen silahın ilk atışında çekme beklemesi `Unlock` ile atlanır.
- Sağ çubuk: 0,5 sn hiç oynamayan yarım itiş ve 1,8 sn hiç oynamayan tam itiş takılı sayılır. Kılıftan eşya alan elin çubuğu ortaya dönene kadar (en çok 0,7 sn) sayılmaz.
- `IsUseless`: bende aynısı olan çanta/hap/bomba seçilmez, yanındaki silah seçilir. Arkadaşın uzun silahı 5 birim daha uzaktan tutulur.

### Eşya tutma titremesi (n28)
- `GetVelocity` fizik eşyalarında hep 0 döner, bu yüzden hız her bildirimde üst üste biniyordu. Gerçek hız genel `GetPhysVelocity(entity)` işlevinden okunur (`ThingSpeed`).
- `CalmThing` dönmeyi söndürür. Tutulan eşyanın sahibi oyuncu olur (gövdeye çarpmaz), bırakınca 0,5 sn sonra geri alınır.
- İki elle tutulan eşya iki hedefin ortasına gider. Büyükler tutulduğu yerden tutulur (`ThingOffsets`).

### Üç uzun silah: sırt, göğüs, el (n29)
- Oyunun tek uzun silah yuvası var. Yeni silah gelirken yuvadaki gövdedeyse betik onu `Rack[yer]` içine kaldırır (`Park`: 0 sırt, 1 göğüs, 2 yedek), çekilince geri getirir (`Unpark`). Alınamazsa `BringBack` eskisini geri verir.
- C++ karşılığı `m_Rack`, `GetInventoryPlace`, `FindWorn`, `PutOnBody`, `MakeRoom`. Uzun silahlar artık `m_FreeStash` kullanmaz.
- Gövdedekilerin sahibi oyuncu gösterilir (botlar almasın). Oyuncu ölünce yere düşerler (`DropRack`). Bölüm geçişinde yalnız yuvadaki silah taşınır.

### Sigarayla yakma (n30)
- Eldeki yanan uç birinin derisine değince (`VrAction::FindSkin`, kemik parçalarına uzaklık) betikte `Singe` çalışır: takım arkadaşı kendi "HurtMajor" sahnesiyle, zombi yanma çığlığıyla bağırır, 2 can (puro 3, zombide iki katı) gider, tutuşmaz.
- Değen yerde 2,4 sn süren çakmak boyunda alev, kemiğe bağlı (`GetSkin`). Aynı kişi 1,7 sn'de bir. Ağza 12 cm'den yakınken çalışmaz. Ayar: `CigaretteBurns=false`.

### Eldekini alma ve eğilme (n31)
- `ItemDistance`: eşyanın kabza noktasına değil, gövdesinin ortasındaki çizgiye uzaklık. El hızlıyken (0,35 m/s, basıştan sonra 0,6 sn) yalnız 7 birim içindeki alınır, durunca 36.
- `VrBody::IsBent`: baş alçalmış ve aşağı bakıyorsa üstteki eşyalar alınmaz. Omuz üstünden sırt hâlâ çalışır, çömelip ileri bakmak etkilemez.
- `script_execute l4d2vr` artık saniyede en çok bir kez.

### Tokat, kusmuk silme, sigara fiskeleme ve söndürme (n32)
- Tokat (`VrAction::Strike` sonunda, boş el + arkadaşın başı): betikte `Slap`, can gitmez, "FriendlyFire" sahnelerinden vurulmayla ilgisi olmayanlar. 10 sn içinde üçüncüde bot da iter. Ayar `Slap=false`.
- Kusmuk: `m_vomitStart` (0x27F0) değişince yüze 13 yeşil leke. El yüzde gezince silinir, bitince istemcideki `m_itTimer.m_timestamp` (0x1FD4) sıfırlanır, oyunun kendi ekran efekti durur. Sunucuya dokunulmaz, zombiler kokuyu almaya devam eder. Ayar `WipeBile=false`.
- Fiske: bırakırken el 0,45 m/s üstündeyse uçar, benzini tutuşturur, birine değerse yakar (`Touch`).
- Söndürme (`StubOut`): duvarda 0,4 sn, deride 0,9 sn bastırınca söner, `PropType::BurnMark` kalır (en çok 30).
- `AddWorldProp(Flame)` artık duvarların arkasında kalıyor.

### Canlı bomba, benzinli zombi, koparılan kol, botların ateşi (n33)
- Bomba (`UpdateBomb` / `Stuff`): tutulan zombinin başına boru bombası 0,3 sn yaklaşınca ağzına girer ("Mouth" ek noktası), 6,5 sn sonra patlar, `info_goal_infected_chase` öbürlerini çeker. Zombi ölürse bomba yere düşer, saymaya devam eder. `LivingBombs=false`.
- Benzin (`Soak`, `UpdateSoaked`): akışın altında 0,35 sn duran zombi ıslanır, damlar. Yakınına alev ya da köz gelince betikte `Ignite`.
- Kol (`TearArm`): cesedin kolu tutulup 2,1 m/s (öbür el de aynı cesetteyse 1,2) çekilince kopar. Eldeki kol betiğin yaptığı `prop_dynamic_override`, yeri istemcide `C_DynamicProp` tablosundan (GetRenderOrigin/Angles) verilir. Cesette `SetupBones` (tablo 13) sonrası üst kol 0,32'ye kısalır, altı sıfırlanır (`HideTorn`). `TearArms=false`.
- Botlar: tutulan zombiye bakan botun `m_afButtonDisabled` ateş ve itme bitleri kapanır (`HoldFire`), hasarı da `dTakeDamage` keser (ateş ve patlama hariç).

### İp tuzağı, kanla yazı, kafaya kova (n34, `vr_fun.cpp`)
- İp: her beşinci silahın yanında rulo. Kavrayıp duvara 0,35 sn dayayınca bir uç bağlanır, ikinci duvarda tuzak olur (en çok 7,7 m, 4 tane, 12 takılmada kopar). Zombinin iki karedeki yolu ipi keserse betikte `Trip`. Uçtan kavrayınca sökülür. `Ropes=false`.
- Kan: kanlı boş el duvara değince el izi, sürtünce iz, parmakla gösterirken ince çizgi. Kan harcanır (`VrLife::UseBlood`). En çok 24 iz, 200 çizgi. `BloodPrints=false`.
- Kova: `ScatterHats` bölüm başında silahların yanına kova, koni, kutu koyar (en çok 9). Eldeki eşya bir kafanın üstünde yavaşça bırakılırsa `PutOnHead`. Kova gözü kapatırsa zombi `CommandABot` ile rastgele dolaşır. Takım arkadaşına da takılır. `Hats=false` yalnız dağıtmayı kapatır.

### Radyo, içki, tek elle doldurma, tabanca oturması (n35)
- Tabanca: çiftte silahlar eller arasında yer değiştirmiyor (`m_IsPairSwapped` hep yanlış). Tabancalar hep durgun pozda çizilir (`VrReload::IsPistol`), sürgüyü atışta mod oynatır. Yana tepme 0,3 yerine 0,05.
- Bombalı zombi: `FleeBomb` 0,3 sn'de bir en uzak açık yöne koşturur. `dTakeDamage` patlama (tam 64) ve itme dışındaki hasarı keser (`IsBomb`).
- İp: `Trip` öldürmez, can 50'ye tamamlanır. Rulolar her üçüncü silahın yanında.
- Radyo (`vr_radio.cpp`): `cs_office/radio.mdl`. Eldeyken istemcide `C_DynamicProp`, şişe `C_PhysicsProp` tablosundan yerleştirilir. Müzik winmm `mciSendStringW` ile ayrı iş parçacığında, `VR/music`, boşsa oyunun jukebox dosyaları. Yerdeyken `info_goal_infected_chase`. `Radio=false`, `RadioVolume=1.0`.
- İçki: cam şişe, 5 yudum, yudum 4 can, sarhoşluk bakışı yatayda ±11 derece sallar. `Drinks=false`.
- Kemer: şarjör çıkıkken silah belde 9 cm sürtülünce yeni şarjör, 10 cm daha sürtünce sürgü. `BeltReload=false`.
- Duman: ağızdan çekince üflenir, 2 m içindeki arkadaş öksürür (`Cough`), sonra kızar (`Complain`).

## Kafa çarpma, koldaki ipler, yakından alma (n36)

- **Çökme:** el bir kenarı tutarken oyuncu üstüne çıkmışsa `VrClimb::Update` merdiven listesine -1 ile bakıyordu. Düzeltildi.
- **İp:** `Trip` düşürmeden önce canı 1000 yapıp sonra eski canı geri yazar, zombi hasar almaz.
- **Yerden alma:** `UnderHand` yana en çok 10 birim (~23 cm), aşağı en çok 44, yukarı 8 birim kabul eder; en çok yandaki uzaklık sayılır. Aşağısı geniş, çünkü oyundaki zemin gerçek zeminden alçakta olabiliyor. Eşya, ip ve radyo da aynı kuralda.
- **Kafa patlatma:** `VrAction::UpdateSmash`. Tutulan zombinin kafası duvara 1,2 m/s üstünde çarparsa sersemler, 2,2 m/s üstünde ya da üçüncü vuruşta patlar. İki elde iki zombi varsa kafalar birbirine vurulabilir. Yeni cesedin kafası `HideHeads` ile gizlenir, duvara `VrFun::Splat` kan sıçratır. Ayar: `SmashHeads`.
- **Koldaki ipler:** `VrFun::m_OnArm`, kol başına en çok 3. İp öbür kolun üstünde bırakılınca takılır, tutunca çıkar.

## Sıra
1. [x] Derleme ve oyunda deneme
2. [x] Bağımsız eller, kolları gizleme
3. [x] İki elle de kavrama, bırakma, yerden alma, ele oturma
4. [ ] Kılıflar (çalışıyor), kılıftaki eşyaların görünmesi (oyunda denenecek), parlama (yazılmadı)
5. [x] Sol elle kavrama, iki elle nişan, iki elde farklı eşya, çift tabanca
6. [x] Karakter kolları, nişangahlar, başlangıçta silah kişiselleştirme (oyunda denenecek)
7. [ ] FPS iyileştirme (HUD iki göz için iki kez çiziliyor)
7. [ ] Gerçek dürbün ve savurarak itme (kod yazıldı, oyunda denenecek)
8. [x] Elle şarjör değiştirme, vücut, fırlatma (oyunda denenecek)
9. [x] Pompa, geri tepme, ağırlık, kaybolan şarjör mermisi, hap/adrenalin, saat, fener (oyunda denenecek)
10. [x] Kit sarma, molotof/boru bombası, duvar, merdiven, silah açısı (oyunda denenecek)
11. [x] Arkadaşa elle yardım, dipçik, boğazdan tutma, silkelenme, omuz, namlu ısısı, silah feneri, çömelme, çınlama (oyunda denenecek)
12. [x] Tutukluk, askı, testere ipi, kan, siper, eşya fırlatma, kenara tırmanma, işaretler, benzin (oyunda denenecek)
