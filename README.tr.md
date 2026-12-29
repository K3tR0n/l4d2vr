# Left 4 Dead 2 VR – Hands Edition

**Yapan: [K3tR0n](https://github.com/K3tR0n)** · **[English README](README.md)**

[sd805/l4d2vr](https://github.com/sd805/l4d2vr) modunun üstüne kuruldu. [sd805](https://github.com/sd805) ve [keyou91](https://github.com/keyou91)'e teşekkürler ([ayrıntı](#teşekkürler)). Oyunda gerçek bir vücudun ve iki gerçek elin olur: silahı kılıftan çeker, şarjörü elinle değiştirir, zombiyi boğazından tutar, tırmanır, yaranı sarar, ip tuzağı kurar, botlarla sigara içersin.

> [!WARNING]
> **Risk sana ait.** Mod oyunun içine girer, bu yüzden VAC korumalı sunuculara modla girme. Başlatıcı oyunu `-insecure` ile açar, oyundan çıkınca modu geri çıkarır. Oyunda yanıp sönen ışıklar ve bolca kan var.

## Gerekenler

- Steam'den Left 4 Dead 2 ve SteamVR, Windows 10 ya da 11
- **Touch tipi kumandalı** bir gözlük (Quest 2 / 3 / Pro, Rift S). Mod **Quest 3 ve ALVR** ile geliştirildi ve denendi. Index ve Vive kumandalarında tutma tuşu henüz ayarlı değil, bu yüzden özelliklerin çoğu çalışmaz.
- İyi bir bilgisayar. RTX 4060'lı dizüstünde 90 Hz'de, ara kare desteğiyle yaklaşık 45 fps veriyor.

## Kurulum

1. [Son sürümden](../../releases) **`L4D2VR.zip`** dosyasını indir, herhangi bir yere çıkar (oyunun klasörüne değil).
2. **`Install.bat`** dosyasını çalıştır. Oyunu kendisi bulur, modu kopyalar, elleri ve kolları **senin oyun ve SteamVR dosyalarından** hazırlar. Birkaç saniye sürer.
3. Gözlüğünü bağla, SteamVR'ı aç, masaüstündeki **`L4D2 VR`** kısayoluna tıkla.
4. Oyunu sen kur: tek kişilik ya da *Arkadaşlarla Oyna → Sunucu Türü: Yerel Sunucu*.

Dosyalar imzalı olmadığı için Windows "bilinmeyen yayımcı" uyarısı verebilir. Çalışan her şeyin kaynağı bu depoda.

`Uninstall.bat` modu kaldırır. Yeni sürümün `Install.bat` dosyası modu günceller, ayarların kalır.

### Bilmen gerekenler

- **Oyunu senin kurman gerekir.** Tutma, kılıflar ve etkileşimlerin çoğu sunucuda çalışır, başkasının sunucusunda çalışmaz.
- Quest'te **el takibini kapat**. Kumanda ile el arasında geçiş olunca tuşlar takılı kalıyor.
- Oyun düz ekranda açılırsa Steam'de *SteamVR Theater* ayarını kapat.

## Tuşlar

| Tuş | Ne yapar |
|---|---|
| **Grip** (iki el) | Basılı tutunca eşyayı tutar. Kılıfta bırakırsan yerine girer, başka yerde düşer ya da fırlar. |
| **Tetik** | O eldekini kullanır. El boşken: belden şarjör, sürgü, çakmak, sigara |
| **X** | Şarjörü düşürür |
| **B** | Kullan (kapı, cephane, düğme), sürgüyü kapatır |
| **A** | Zıplama |
| **Y** | Duraklatma |
| **Sol çubuk** | Yürüme, basınca çömelme. Gerçekten çömelmek de olur. |
| **Sağ çubuk** | Dönme. Yukarı: skor. Aşağı basılı tutunca boyunu yeniden ölçer. |

### Kılıflar

| Yer | Eşya |
|---|---|
| Sağ omuz | Ana silah. İkincisi göğsünde asılı durur. |
| Sol omuz | İlk yardım çantası, defibrilatör, cephane paketi |
| Sağ bel | Tabanca ya da yakın dövüş silahı |
| Sol bel | Molotof, boru bombası, kusmuk |
| Göğsün ortası | Hap, adrenalin |

## Özellikler

### Eller ve vücut
- Birbirinden bağımsız iki el, parmaklar kumandayı takip eder
- Oynadığın karakterin kendi kolları (istersen eldiven)
- Aşağı bakınca görünen gövde ve bacaklar, üstünde taşıdığın eşyalar
- Eller ve silahlar duvardan geçmez, duvara dayanır
- Gerçekten çömelince oyunda da çömelme

### Taşıma
- Omuzlarda, belde ve göğüste kılıflar (bkz. [Kılıflar](#kılıflar))
- Aynı anda üç uzun silah: sırt, göğüs, el
- Yerden, elinin tam altındaki eşyayı alma
- Eşyayı elden ele geçirme, bırakma, fırlatma
- Arkadaşının üstünden eşya alma, ona eşya verme

### Silahlar
- İki elde iki farklı silah, aynı anda ateş
- Çift tabanca, her el kendi nişanını alır
- Silahı iki elle tutma, dipçiği omza dayama
- Silahına göre geri tepme ve ağırlık
- Isındıkça kızaran, duman çıkaran namlu
- Çok ısınınca tutukluk, sürgüyü çekerek açma
- Silah feneri ve göğüs feneri
- İpini çekerek çalıştırılan testere

### Elle dolum
- Şarjörü düşürme, belden yenisini alıp takma
- Sürgüyü elle çekme, namludaki mermiye bakma
- Pompalıya tek tek fişek takma, her atışta pompalama
- Silahı kemere sürterek tek elle doldurma
- Cephane yığınından elle şarjör alma
- Düşen şarjördeki mermilerin kaybolması (kapatılabilir)
- Elindeki şarjörün yanında kalan mermi sayısı

### Dürbün ve nişangahlar
- İçinden bakılan gerçek 4x dürbün
- Bulup silahına taktığın dört nişangah: açık nişangah, tüp kırmızı nokta, holografik, 3x
- Değiştirilebilen nokta rengi

### Sağlık ve hayatta kalma
- Sargıyı koluna ya da arkadaşına dolama
- Hapı ağzına atma, adrenalini bacağına saplama
- Can, mermi ve takımı gösteren kol saati
- Can azken titreyen eller, nefes sesi, topallama, kan damlaması
- Tutuşan giysiyi elinle vurarak söndürme
- Yüzündeki kanı ve kusmuğu elinle silme
- Patlamada ve küçük odada ateş edince kulak çınlaması
- Yağmurlu haritalarda nefes buharı

### Hareket ve çevre
- Merdivene elinle tırmanma, öbür elle ateş etme
- Kenarlara tutunup yukarı çıkma
- Kapıyı iterek ya da kavrayarak açma
- Eşyaları tutma, sürükleme, fırlatma, kapıya barikat kurma

### Ateş ve bombalar
- Molotofu ve boru bombasını çakmakla ya da yanan sigarayla yakma
- Yere benzin döküp yakma
- Zombinin üstüne benzin döküp tutuşturma

### Zombiler
- Yumruk, dipçik ve silahla vurma
- Boğazından tutma, siper etme
- Kafasını duvara vurup patlatma
- İki zombinin kafasını birbirine vurma
- Ağzına boru bombası sokma, zombinin kaçması
- Cesedin kolunu koparma, ceset sürükleme
- Üstüne atlayanı silkeleme
- Smoker'ın dilini kesme ya da çekme
- Bıçağın saplanması, geri çekerek çıkarma
- Sigarayla yakma

### Takım arkadaşları
- Yerdekini elinden tutup kaldırma
- El işaretleri: dur, bak, gel
- Tokat atma, üçüncüsünde karşılık verirler
- Botlar tuttuğun zombiye ateş etmez

### Eğlence
- **Sigara ve puro:** yanıp kısalır, külü düşer, dumanı tüter. Kulağının arkasına koyar, fiskeyle atar, duvarda söndürürsün.
- **Duman üfleme:** arkadaşların öksürür ve kızar
- **İp tuzağı:** iki duvar arasına gerersin, zombiler takılıp düşer. Yedek ipler kolunda durur.
- **Kova:** zombinin ya da arkadaşının kafasına takarsın. Gözü kapanan zombi yolunu şaşırır.
- **Kanlı el:** duvara iz bırakır, parmağınla yazı yazarsın
- **Radyo:** `Left 4 Dead 2\VR\music` klasöründeki kendi müziğini çalar, omzunda taşırsın, yerdeyken zombileri çeker. Tetik: aç ve kapa, basılı tut: sonraki şarkı.
- **İçki:** şişeden içersin, biraz can verir ama başın döner

## Ayarlar

`Left 4 Dead 2\VR\config.txt` dosyasını aç. Kaydettiğin anda, oyun açıkken bile geçerli olur. En çok işe yarayanlar:

| Ayar | |
|---|---|
| `SnapTurning`, `SnapTurnAngle`, `TurnSpeed` | Dönme şekli |
| `GunAngle` | Silahın kaç derece aşağı baktığı. Nişan alırken bileğin rahat değilse değiştir. |
| `Recoil`, `WeaponWeight` | `1.0` normal, `0` kapalı |
| `ManualReload`, `PumpAction`, `GunJams` | `false` yaparsan silahlar basitleşir |
| `LoseMagazineAmmo` | `false` yaparsan düşen şarjördeki mermi kaybolmaz |
| `VRArms` | `false` yaparsan karakterin kolu yerine eldiven görünür |

Diğer her özelliğin de adından anlaşılan bir ayarı var: `Cigarettes`, `TearArms`, `Ropes` gibi.

## Sorun olursa

| Sorun | Çözüm |
|---|---|
| Eller görünmüyor | `Install.bat` dosyasını yeniden çalıştır, neyi hazırlayamadığını yazar. |
| "Başka bir d3d9.dll var" | Oyun klasöründe eski bir VR modu ya da grafik aracı var. O dosyayı başka yere taşı. |
| Düşük fps | SteamVR çözünürlüğünü ve oyunun grafik ayarlarını düşür, gözlüğü 72 Hz yap |
| Çökme | Önce atölye eklentilerini kapat. Sonra oyun klasöründeki `vrmod_log.txt` dosyasının sonuna bak, modun en son ne yaptığı yazar. |

## Kendin derlemek

Git ve *Desktop development with C++* kurulu Visual Studio 2022 gerekir.

```
git clone --recurse-submodules https://github.com/K3tR0n/l4d2vr.git
cd l4d2vr
build.bat
```

Sonuç: `Release\L4D2VR.zip`. `build.bat` dürbünün ihtiyaç duyduğu `patches/dxvk-scope.patch` yamasını da uygular, bu yüzden Visual Studio'da derlemeden önce bir kez çalıştır. Tasarım notları: [TASARIM.md](TASARIM.md).

## Teşekkürler

Hands Edition'ı **[K3tR0n](https://github.com/K3tR0n)** yaptı. Onlar olmasa olmazdı:

- **[sd805](https://github.com/sd805)**: her şeyin üstüne kurulduğu VR modunu yaptı: [sd805/l4d2vr](https://github.com/sd805/l4d2vr). Ona ve moda katkı veren herkese teşekkürler.
- **[keyou91](https://github.com/keyou91)**: ellerin çizimi onun kodundan yola çıkıyor: [keyou91/l4d2vr](https://github.com/keyou91/l4d2vr). Teşekkürler!

Kullanılan diğer projeler: [dxvk](https://github.com/doitsujin/dxvk), [VirtualFortress2](https://github.com/PinkMilkProductions/VirtualFortress2), [gmcl_openvr](https://github.com/Planimeter/gmcl_openvr/), [source-sdk-2013](https://github.com/ValveSoftware/source-sdk-2013/), [MinHook](https://github.com/TsudaKageyu/minhook), [OpenVR](https://github.com/ValveSoftware/openvr).

Asıl projenin lisansı yok, bu yüzden bu sürüm de sana bir lisans veremez. Kod yazarlarına aittir. Left 4 Dead 2 ve SteamVR Valve'a aittir. Bu bir hayran projesidir, Valve ile ilgisi yoktur ve içinde oyunun hiçbir dosyası yoktur.
