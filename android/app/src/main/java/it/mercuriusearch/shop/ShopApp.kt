package it.mercuriusearch.shop

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.ImageLoader
import coil.compose.rememberAsyncImagePainter
import coil.decode.SvgDecoder
import coil.request.ImageRequest
import kotlinx.coroutines.delay

private val Red = Color(0xFFC8102E)
private val Ink = Color(0xFF2A1214)
private val Muted = Color(0xFF8D3038)
private val Line = Color(0xFFF3D0D3)
private val Site = "https://mercuriusearch.apps.grok.bot"
private const val Instagram = "https://www.instagram.com/mercuriusearch"

private sealed interface Screen {
    data object Home : Screen
    data class Category(val name: String) : Screen
    data class Detail(val id: String) : Screen
    data object Lookbook : Screen
    data object Care : Screen
}

@Composable
fun ShopApp() {
    val context = LocalContext.current
    val catalog = remember { Catalog.load(context) }
    val imageLoader = remember {
        ImageLoader.Builder(context).components { add(SvgDecoder.Factory()) }.build()
    }
    val stack = remember { androidx.compose.runtime.mutableStateListOf<Screen>(Screen.Home) }
    val screen = stack.last()
    BackHandler(enabled = stack.size > 1) { stack.removeAt(stack.lastIndex) }
    val open: (Screen) -> Unit = { stack.add(it) }
    val back: () -> Unit = { if (stack.size > 1) stack.removeAt(stack.lastIndex) }

    MaterialTheme(
        colorScheme = lightColorScheme(
            primary = Red,
            onPrimary = Color.White,
            background = Color.White,
            surface = Color.White,
        ),
    ) {
        Surface(color = Color.White, modifier = Modifier.fillMaxSize()) {
            Column(
                Modifier
                    .fillMaxSize()
                    .statusBarsPadding()
                    .navigationBarsPadding(),
            ) {
                TopBar(
                    showBack = stack.size > 1,
                    onBack = back,
                    onInstagram = { openUrl(context, Instagram) },
                )
                when (screen) {
                    Screen.Home -> HomeScreen(catalog, imageLoader, open)
                    is Screen.Category -> CategoryScreen(catalog, screen.name, imageLoader, open)
                    is Screen.Detail -> ProductScreen(catalog.byId(screen.id), imageLoader) {
                        openUrl(context, "$Site/prodotto.html?id=${screen.id}")
                    }
                    Screen.Lookbook -> LookbookScreen(catalog, imageLoader, open)
                    Screen.Care -> CareScreen()
                }
            }
        }
    }
}

@Composable
private fun TopBar(showBack: Boolean, onBack: () -> Unit, onInstagram: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .background(Red)
            .padding(horizontal = 8.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (showBack) {
            TextButton(onClick = onBack) { Text("Indietro", color = Color.White) }
        }
        Text(
            "MercuriuSearch",
            color = Color.White,
            fontWeight = FontWeight.Bold,
            fontSize = 18.sp,
            modifier = Modifier.weight(1f).padding(start = 8.dp),
        )
        TextButton(onClick = onInstagram) { Text("@mercuriusearch", color = Color.White) }
    }
}

@Composable
private fun HomeScreen(
    catalog: Catalog,
    loader: ImageLoader,
    open: (Screen) -> Unit,
) {
    val slides = catalog.novita.ifEmpty { catalog.products.take(6) }
    val pager = rememberPagerState(pageCount = { slides.size.coerceAtLeast(1) })
    LaunchedEffect(slides.size) {
        if (slides.size < 2) return@LaunchedEffect
        while (true) {
            delay(3500)
            val next = (pager.currentPage + 1) % slides.size
            pager.animateScrollToPage(next)
        }
    }
    LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        item {
            Text("Nuovi prodotti", color = Red, fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(8.dp))
            HorizontalPager(state = pager, modifier = Modifier.fillMaxWidth().height(280.dp)) { page ->
                val product = slides[page]
                ProductCard(product, loader, Modifier.fillMaxSize()) { open(Screen.Detail(product.id)) }
            }
            Text(
                "${pager.currentPage + 1} / ${slides.size}",
                color = Muted,
                modifier = Modifier.padding(top = 6.dp),
            )
        }
        item {
            Text("Sezioni", color = Ink, fontWeight = FontWeight.SemiBold, fontSize = 20.sp)
            Spacer(Modifier.height(8.dp))
            LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                items(Catalog.sections) { name ->
                    SectionChip(name) { open(Screen.Category(name)) }
                }
                item { SectionChip("Lookbook") { open(Screen.Lookbook) } }
                item { SectionChip("Cura e taglie") { open(Screen.Care) } }
            }
        }
        item {
            Text(
                "Catalogo del negozio su $Site. Instagram: @mercuriusearch.",
                color = Muted,
            )
        }
    }
}

@Composable
private fun SectionChip(label: String, onClick: () -> Unit) {
    Text(
        label,
        color = Red,
        modifier = Modifier
            .clip(RoundedCornerShape(20.dp))
            .border(1.dp, Red, RoundedCornerShape(20.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 8.dp),
    )
}

@Composable
private fun CategoryScreen(
    catalog: Catalog,
    name: String,
    loader: ImageLoader,
    open: (Screen) -> Unit,
) {
    val items = catalog.products.filter { it.category == name }
    LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item { Text(name, fontSize = 28.sp, fontWeight = FontWeight.Bold, color = Ink) }
        items(items, key = { it.id }) { product ->
            ProductRow(product, loader) { open(Screen.Detail(product.id)) }
        }
    }
}

@Composable
private fun ProductScreen(product: Product?, loader: ImageLoader, onSite: () -> Unit) {
    if (product == null) {
        Text("Capo non trovato.", modifier = Modifier.padding(16.dp))
        return
    }
    LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        item { AssetImage(product.image, loader, Modifier.fillMaxWidth().height(360.dp)) }
        item { Text(product.name, fontSize = 28.sp, fontWeight = FontWeight.Bold, color = Ink) }
        item { Text("${product.price} €", color = Red, fontSize = 22.sp, fontWeight = FontWeight.SemiBold) }
        item { Text(product.category, color = Muted) }
        item { Text(product.description, color = Ink) }
        item { Text("Colori: ${product.colors.joinToString()}", color = Ink) }
        item { Text("Taglie: ${product.sizes.joinToString()}", color = Ink) }
        item {
            Button(onClick = onSite, colors = ButtonDefaults.buttonColors(containerColor = Red)) {
                Text("Apri la scheda sul sito")
            }
        }
    }
}

@Composable
private fun LookbookScreen(catalog: Catalog, loader: ImageLoader, open: (Screen) -> Unit) {
    LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
        item {
            Text("Lookbook", fontSize = 28.sp, fontWeight = FontWeight.Bold, color = Ink)
            Text("Tre look, drop 06.", color = Muted)
        }
        items(catalog.looks, key = { it.id }) { look ->
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                AssetImage(look.image, loader, Modifier.fillMaxWidth().height(220.dp))
                Text(look.kicker, color = Red, fontWeight = FontWeight.SemiBold)
                Text(look.title, fontSize = 22.sp, fontWeight = FontWeight.Bold, color = Ink)
                Text(look.text, color = Ink)
                look.productIds.mapNotNull { catalog.byId(it) }.forEach { product ->
                    Text(
                        product.name,
                        color = Red,
                        modifier = Modifier.clickable { open(Screen.Detail(product.id)) },
                    )
                }
            }
        }
    }
}

@Composable
private fun CareScreen() {
    LazyColumn(contentPadding = PaddingValues(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        item { Text("Cura e taglie", fontSize = 28.sp, fontWeight = FontWeight.Bold, color = Ink) }
        item {
            Text(
                "La vestibilità è ampia: tra due taglie, la più piccola stringe il volume, la più grande lascia aria.",
                color = Ink,
            )
        }
        item { Text("Guida taglie", fontWeight = FontWeight.SemiBold, color = Red) }
        item { Text("XS  petto 84–88 · vita 66–70 · fianchi 88–92", color = Ink) }
        item { Text("S   petto 88–92 · vita 70–74 · fianchi 92–96", color = Ink) }
        item { Text("M   petto 92–98 · vita 74–80 · fianchi 96–102", color = Ink) }
        item { Text("L   petto 98–104 · vita 80–86 · fianchi 102–108", color = Ink) }
        item { Text("XL  petto 104–112 · vita 86–94 · fianchi 108–116", color = Ink) }
        item { Text("Acqua", fontSize = 22.sp, fontWeight = FontWeight.Bold, color = Ink) }
        item {
            Text(
                "L’acqua entra solo nel lavaggio, mai nel taglio. Si usa fredda, poca, e si lascia andare via: il capo non resta in ammollo.",
                color = Ink,
            )
        }
        item { CareRule("Fredda", "Felpe, pantaloni, shorts, calzini, t-shirt e merino: acqua fredda. Il caldo restringe la lana e stinge il nero.") }
        item { CareRule("Poca", "A mano o in ciclo breve. Niente vasca piena e niente ammollo della notte.") }
        item { CareRule("Fuori", "Cappotti, camicie di seta, abiti, pellicce e scarpe non vanno in acqua. Panno umido solo sul nylon e sulla tomaia.") }
        item { CareRule("Asciutta", "Stendi in piano o su gruccia larga. L’acqua che resta nel tessuto si toglie all’aria, non in asciugatrice sul bianco e sulla lana.") }
    }
}

@Composable
private fun CareRule(title: String, body: String) {
    Column(Modifier.fillMaxWidth().border(1.dp, Line).padding(10.dp)) {
        Text(title, fontWeight = FontWeight.Bold, color = Red)
        Text(body, color = Ink)
    }
}

@Composable
private fun ProductCard(product: Product, loader: ImageLoader, modifier: Modifier, onClick: () -> Unit) {
    Box(modifier.clip(RoundedCornerShape(8.dp)).clickable(onClick = onClick)) {
        AssetImage(product.image, loader, Modifier.fillMaxSize())
        Column(
            Modifier
                .align(Alignment.BottomStart)
                .fillMaxWidth()
                .background(Color.White.copy(alpha = 0.92f))
                .padding(10.dp),
        ) {
            if (product.tag.isNotBlank()) Text(product.tag, color = Red, fontSize = 12.sp)
            Text(product.name, fontWeight = FontWeight.Bold, color = Ink)
            Text("${product.price} €", color = Red)
        }
    }
}

@Composable
private fun ProductRow(product: Product, loader: ImageLoader, onClick: () -> Unit) {
    Row(
        Modifier
            .fillMaxWidth()
            .border(1.dp, Line)
            .clickable(onClick = onClick)
            .padding(8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        AssetImage(product.image, loader, Modifier.size(72.dp, 96.dp))
        Spacer(Modifier.width(12.dp))
        Column {
            Text(product.name, fontWeight = FontWeight.SemiBold, color = Ink)
            Text("${product.price} €", color = Red)
        }
    }
}

@Composable
private fun AssetImage(path: String, loader: ImageLoader, modifier: Modifier) {
    val context = LocalContext.current
    val request = ImageRequest.Builder(context).data("file:///android_asset/$path").build()
    Image(
        painter = rememberAsyncImagePainter(request, imageLoader = loader),
        contentDescription = null,
        modifier = modifier.background(Line),
        contentScale = ContentScale.Crop,
    )
}

private fun openUrl(context: android.content.Context, url: String) {
    context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)))
}
