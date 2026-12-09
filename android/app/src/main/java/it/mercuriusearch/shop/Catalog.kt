package it.mercuriusearch.shop

import android.content.Context
import org.json.JSONObject

data class Product(
    val id: String,
    val name: String,
    val price: Int,
    val category: String,
    val colors: List<String>,
    val sizes: List<String>,
    val image: String,
    val featured: Boolean,
    val tag: String,
    val description: String,
)

data class Look(
    val id: String,
    val kicker: String,
    val title: String,
    val text: String,
    val image: String,
    val productIds: List<String>,
)

data class Catalog(
    val products: List<Product>,
    val looks: List<Look>,
) {
    fun byId(id: String): Product? = products.find { it.id == id }

    val novita: List<Product> = products.filter { it.tag == "Novità" || it.tag == "Dal negozio Next" }

    companion object {
        val sections = listOf("Shorts", "Calzini", "Cappelli", "Accessori", "Scarpe")

        fun load(context: Context): Catalog {
            val raw = context.assets.open("catalog.json").bufferedReader().use { it.readText() }
            val root = JSONObject(raw)
            val productsJson = root.getJSONArray("products")
            val products = buildList {
                for (i in 0 until productsJson.length()) {
                    val item = productsJson.getJSONObject(i)
                    add(
                        Product(
                            id = item.getString("id"),
                            name = item.getString("name"),
                            price = item.getInt("price"),
                            category = item.getString("category"),
                            colors = item.getJSONArray("colors").toStrings(),
                            sizes = item.getJSONArray("sizes").toStrings(),
                            image = item.getString("image"),
                            featured = item.optBoolean("featured"),
                            tag = item.optString("tag"),
                            description = item.getString("description"),
                        ),
                    )
                }
            }
            val looksJson = root.getJSONArray("looks")
            val looks = buildList {
                for (i in 0 until looksJson.length()) {
                    val item = looksJson.getJSONObject(i)
                    add(
                        Look(
                            id = item.getString("id"),
                            kicker = item.getString("kicker"),
                            title = item.getString("title"),
                            text = item.getString("text"),
                            image = item.getString("image"),
                            productIds = item.getJSONArray("productIds").toStrings(),
                        ),
                    )
                }
            }
            return Catalog(products, looks)
        }
    }
}

private fun org.json.JSONArray.toStrings(): List<String> =
    List(length()) { index -> getString(index) }
